// Exercises Session against a simulated device: handshake, ACK waits, chunking, timeout.
#include <cassert>
#include <iostream>
#include <thread>

#include "pixelcolor/image.hpp"
#include "pixelcolor/session.hpp"

using namespace pixelcolor;

struct FakeDevice : IBleTransport {
    std::function<void(const Bytes&)> handler;
    std::vector<Bytes> writes;
    bool ack = true;
    int device_type = 129;  // 32x32
    size_t pending = 0;     // bytes of the current message still expected

    void set_notify_handler(std::function<void(const Bytes&)> h) override { handler = std::move(h); }
    void write(const Bytes& c) override {
        writes.push_back(c);
        // device-info request: 8 bytes starting 08 00 01 80
        if (c.size() == 8 && c[0] == 8 && c[2] == 1 && c[3] == 0x80) {
            Bytes r(11, 0);
            r[0] = 11; r[4] = uint8_t(device_type); r[10] = 255;
            std::thread([this, r] { handler(r); }).detach();
            return;
        }
        if (!ack) return;
        // every message with a LE16 length prefix gets ACKed once fully received
        if (pending == 0) pending = c[0] | (c[1] << 8);
        pending -= std::min(pending, c.size());
        if (pending == 0) {
            // 05 00 00 00 03 -> window + final ACK
            std::thread([this] { handler(Bytes{0x05, 0, 0, 0, 0x03}); }).detach();
        }
    }
};

int main() {
    auto dev = std::make_shared<FakeDevice>();
    Session s(dev, std::chrono::milliseconds(500));
    const DeviceInfo& info = s.start();
    assert(info.width == 32 && info.height == 32);

    // single-window command with ack
    dev->writes.clear();
    s.execute(set_brightness(50));
    assert(dev->writes.size() == 1);

    // multi-window / multi-chunk transfer: 30 KB payload -> 3 windows, each chunked at 244 bytes
    Bytes big(30 * 1024, 0xAB);
    SendPlan p = build_image_send_plan(big, false, "t", 0);
    assert(p.windows.size() == 3);
    dev->writes.clear();
    dev->pending = 0;
    s.execute(p);
    size_t total = 0;
    for (auto& w : dev->writes) { assert(w.size() <= 244); total += w.size(); }
    size_t expect = 0;
    for (auto& w : p.windows) expect += w.data.size();
    assert(total == expect);

    // timeout when device does not ack
    dev->ack = false;
    bool threw = false;
    try { s.execute(set_brightness(10)); } catch (const NoAckError&) { threw = true; }
    assert(threw);

    // commands that don't need an ack never block
    s.execute(set_pixel(1, 1, "ff0000"));

    std::cout << "session tests passed\n";
}
