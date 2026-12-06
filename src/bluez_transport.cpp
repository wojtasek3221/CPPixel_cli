#include "pixelcolor/bluez_transport.hpp"

#include <gio/gio.h>

#include <algorithm>
#include <cctype>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace pixelcolor {

namespace {
const char* kBus = "org.bluez";

struct GErr {
    GError* e = nullptr;
    ~GErr() { if (e) g_error_free(e); }
    std::string msg() const { return e ? e->message : "unknown error"; }
};
template <class T> struct GUnref {
    T* p;
    explicit GUnref(T* x = nullptr) : p(x) {}
    ~GUnref() { if (p) g_object_unref(p); }
};
struct VarUnref {
    GVariant* v;
    explicit VarUnref(GVariant* x = nullptr) : v(x) {}
    ~VarUnref() { if (v) g_variant_unref(v); }
};
}  // namespace

struct BluezTransport::Impl {
    GDBusConnection* conn = nullptr;
    GMainLoop* loop = nullptr;
    std::thread loop_thread;
    std::string dev_path, write_path, notify_path;
    guint sub_id = 0;
    std::mutex mu;
    std::function<void(const Bytes&)> handler;
    std::chrono::seconds timeout;

    GVariant* call(const std::string& path, const char* iface, const char* method, GVariant* params,
                   const GVariantType* reply = nullptr, int timeout_ms = 10000) {
        GErr err;
        GVariant* r = g_dbus_connection_call_sync(conn, kBus, path.c_str(), iface, method, params, reply,
                                                  G_DBUS_CALL_FLAGS_NONE, timeout_ms, nullptr, &err.e);
        if (!r) throw std::runtime_error(std::string("BlueZ ") + iface + "." + method + " failed: " + err.msg());
        return r;
    }

    GVariant* managed_objects() {
        return call("/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", nullptr,
                    G_VARIANT_TYPE("(a{oa{sa{sv}}})"));
    }

    bool device_exists() {
        VarUnref r(managed_objects());
        GVariant* objs = g_variant_get_child_value(r.v, 0);
        VarUnref o(objs);
        GVariantIter it;
        g_variant_iter_init(&it, objs);
        const gchar* path;
        GVariant* ifaces;
        while (g_variant_iter_next(&it, "{&o@a{sa{sv}}}", &path, &ifaces)) {
            VarUnref i(ifaces);
            if (dev_path == path) return true;
        }
        return false;
    }

    bool get_bool_prop(const std::string& path, const char* iface, const char* prop) {
        VarUnref r(call(path, "org.freedesktop.DBus.Properties", "Get", g_variant_new("(ss)", iface, prop),
                        G_VARIANT_TYPE("(v)")));
        GVariant* v;
        g_variant_get(r.v, "(v)", &v);
        VarUnref vv(v);
        return g_variant_get_boolean(vv.v);
    }

    void find_characteristics() {
        VarUnref r(managed_objects());
        GVariant* objs = g_variant_get_child_value(r.v, 0);
        VarUnref o(objs);
        GVariantIter it;
        g_variant_iter_init(&it, objs);
        const gchar* path;
        GVariant* ifaces;
        while (g_variant_iter_next(&it, "{&o@a{sa{sv}}}", &path, &ifaces)) {
            VarUnref i(ifaces);
            if (std::string(path).rfind(dev_path + "/", 0) != 0) continue;
            GVariant* props = g_variant_lookup_value(ifaces, "org.bluez.GattCharacteristic1", G_VARIANT_TYPE("a{sv}"));
            if (!props) continue;
            VarUnref p(props);
            const gchar* uuid = nullptr;
            if (!g_variant_lookup(props, "UUID", "&s", &uuid)) continue;
            std::string u = uuid;
            if (u == kWriteUuid) write_path = path;
            else if (u == kNotifyUuid) notify_path = path;
        }
    }

    static void on_props_changed(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
                                 GVariant* params, gpointer user) {
        auto* self = static_cast<Impl*>(user);
        const gchar* iface;
        GVariant* changed;
        GVariant* inval;
        g_variant_get(params, "(&s@a{sv}@as)", &iface, &changed, &inval);
        VarUnref c(changed), iv(inval);
        if (std::string(iface) != "org.bluez.GattCharacteristic1") return;
        GVariant* val = g_variant_lookup_value(changed, "Value", G_VARIANT_TYPE("ay"));
        if (!val) return;
        VarUnref v(val);
        gsize n = 0;
        const guint8* d = static_cast<const guint8*>(g_variant_get_fixed_array(val, &n, 1));
        Bytes data(d, d + n);
        std::function<void(const Bytes&)> h;
        {
            std::lock_guard<std::mutex> lk(self->mu);
            h = self->handler;
        }
        if (h) h(data);
    }
};

BluezTransport::BluezTransport(const std::string& address, const std::string& adapter, std::chrono::seconds timeout)
    : impl_(std::make_unique<Impl>()) {
    Impl& I = *impl_;
    I.timeout = timeout;
    GErr err;
    I.conn = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &err.e);
    if (!I.conn) throw std::runtime_error("Cannot connect to the system D-Bus: " + err.msg());

    std::string mac = address;
    for (auto& c : mac) c = c == ':' ? '_' : char(std::toupper((unsigned char)c));
    const std::string adapter_path = "/org/bluez/" + adapter;
    I.dev_path = adapter_path + "/dev_" + mac;

    // Run a main loop thread so D-Bus signals (notifications) are dispatched.
    I.loop = g_main_loop_new(nullptr, FALSE);
    I.loop_thread = std::thread([loop = I.loop] { g_main_loop_run(loop); });

    try {
        // 1. make sure BlueZ knows the device (scan briefly if not)
        if (!I.device_exists()) {
            bool started = false;
            try {
                I.call(adapter_path, "org.bluez.Adapter1", "StartDiscovery", nullptr);
                started = true;
            } catch (...) {}
            auto deadline = std::chrono::steady_clock::now() + timeout;
            while (!I.device_exists()) {
                if (std::chrono::steady_clock::now() > deadline) {
                    if (started) try { I.call(adapter_path, "org.bluez.Adapter1", "StopDiscovery", nullptr); } catch (...) {}
                    throw std::runtime_error("Device " + address + " not found (is it on and in range?)");
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
            }
            if (started) try { I.call(adapter_path, "org.bluez.Adapter1", "StopDiscovery", nullptr); } catch (...) {}
        }
        // 2. connect and wait for GATT discovery
        if (!I.get_bool_prop(I.dev_path, "org.bluez.Device1", "Connected"))
            I.call(I.dev_path, "org.bluez.Device1", "Connect", nullptr, nullptr, int(timeout.count()) * 1000);
        auto deadline = std::chrono::steady_clock::now() + timeout;
        while (!I.get_bool_prop(I.dev_path, "org.bluez.Device1", "ServicesResolved")) {
            if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("GATT services were not resolved in time");
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        // 3. characteristics
        I.find_characteristics();
        if (I.write_path.empty() || I.notify_path.empty())
            throw std::runtime_error("Device does not expose the expected fa02/fa03 characteristics");
    } catch (...) {
        g_main_loop_quit(I.loop);
        I.loop_thread.join();
        g_main_loop_unref(I.loop);
        g_object_unref(I.conn);
        I.loop = nullptr;
        I.conn = nullptr;
        throw;
    }
}

void BluezTransport::set_notify_handler(std::function<void(const Bytes&)> handler) {
    Impl& I = *impl_;
    {
        std::lock_guard<std::mutex> lk(I.mu);
        I.handler = std::move(handler);
    }
    if (I.sub_id) return;  // already subscribed and notifying
    I.sub_id = g_dbus_connection_signal_subscribe(I.conn, kBus, "org.freedesktop.DBus.Properties", "PropertiesChanged",
                                                  I.notify_path.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
                                                  &Impl::on_props_changed, &I, nullptr);
    I.call(I.notify_path, "org.bluez.GattCharacteristic1", "StartNotify", nullptr);
}

void BluezTransport::write(const Bytes& chunk) {
    Impl& I = *impl_;
    GVariant* data = g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, chunk.data(), chunk.size(), 1);
    GVariantBuilder opts;
    g_variant_builder_init(&opts, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&opts, "{sv}", "type", g_variant_new_string("request"));  // write with response
    VarUnref r(I.call(I.write_path, "org.bluez.GattCharacteristic1", "WriteValue",
                      g_variant_new("(@ay@a{sv})", data, g_variant_builder_end(&opts)), nullptr));
}

BluezTransport::~BluezTransport() {
    Impl& I = *impl_;
    if (!I.conn) return;
    try { if (I.sub_id) I.call(I.notify_path, "org.bluez.GattCharacteristic1", "StopNotify", nullptr); } catch (...) {}
    if (I.sub_id) g_dbus_connection_signal_unsubscribe(I.conn, I.sub_id);
    try { I.call(I.dev_path, "org.bluez.Device1", "Disconnect", nullptr); } catch (...) {}
    g_main_loop_quit(I.loop);
    if (I.loop_thread.joinable()) I.loop_thread.join();
    g_main_loop_unref(I.loop);
    g_object_unref(I.conn);
}

}  // namespace pixelcolor
