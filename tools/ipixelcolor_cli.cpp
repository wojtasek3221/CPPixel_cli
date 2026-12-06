// pixelcolor_cli - offline front-end: builds the exact BLE packets for any command.
//
//   pixelcolor_cli [--size WxH] [--dump] -c send_text "Hello" color=ff0000 -c set_brightness 50
//
// --dump prints every window as hex instead of sending.
// With a -DPIXELCOLOR_BLUEZ=ON build: pixelcolor_cli --bluez AA:BB:CC:DD:EE:FF [--adapter hci0] -c ...
#include <iostream>
#include <sstream>

#include "pixelcolor/commands.hpp"
#include "pixelcolor/device_info.hpp"
#include "pixelcolor/session.hpp"
#ifdef PIXELCOLOR_HAVE_BLUEZ
#include "pixelcolor/bluez_transport.hpp"
#endif

using namespace pixelcolor;

int main(int argc, char** argv) {
    std::optional<DeviceInfo> di;
    std::vector<std::vector<std::string>> cmds;
    bool dump = false;
    std::string bluez_addr, adapter = "hci0";
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--size" && i + 1 < argc) {
            std::string s = argv[++i];
            size_t x = s.find('x');
            if (x == std::string::npos) { std::cerr << "--size expects WxH\n"; return 2; }
            di = make_device_info(std::stoi(s.substr(0, x)), std::stoi(s.substr(x + 1)));
        } else if (a == "--bluez" && i + 1 < argc) {
            bluez_addr = argv[++i];
        } else if (a == "--adapter" && i + 1 < argc) {
            adapter = argv[++i];
        } else if (a == "--dump") {
            dump = true;
        } else if (a == "--list") {
            for (auto& n : command_names()) std::cout << n << "\n";
            return 0;
        } else if (a == "-c" && i + 1 < argc) {
            cmds.emplace_back();
            cmds.back().push_back(argv[++i]);
            while (i + 1 < argc && std::string(argv[i + 1]) != "-c" && std::string(argv[i + 1]).rfind("--", 0) != 0)
                cmds.back().push_back(argv[++i]);
        } else {
            std::cerr << "usage: pixelcolor_cli [--size WxH] --dump -c COMMAND [PARAMS...] ...\n       pixelcolor_cli --list\n";
            return 2;
        }
    }
    if (cmds.empty()) { std::cerr << "no command given (-c)\n"; return 2; }
    int rc = 0;
    if (!dump) {
#ifdef PIXELCOLOR_HAVE_BLUEZ
        if (bluez_addr.empty()) { std::cerr << "give --bluez ADDRESS (or --dump)\n"; return 2; }
        try {
            auto ble = std::make_shared<BluezTransport>(bluez_addr, adapter);
            Session s(ble);
            const DeviceInfo& info = s.start();
            std::cerr << info.to_string() << "\n";
            for (auto& c : cmds) {
                std::vector<std::string> params(c.begin() + 1, c.end());
                s.run(c[0], parse_command_args(params));
                std::cerr << "ok: " << c[0] << "\n";
            }
        } catch (const std::exception& e) {
            std::cerr << "error: " << e.what() << "\n";
            return 1;
        }
        return 0;
#else
        std::cerr << "No BLE backend in this build (configure with -DPIXELCOLOR_BLUEZ=ON); use --dump to print packets.\n";
        return 2;
#endif
    }
    for (auto& c : cmds) {
        try {
            std::vector<std::string> params(c.begin() + 1, c.end());
            SendPlan plan = build_command(c[0], parse_command_args(params), di ? &*di : nullptr);
            std::cout << "# " << plan.id << " windows=" << plan.windows.size()
                      << " ack_per_window=" << plan.ack_policy.ack_per_window << " ack_final=" << plan.ack_policy.ack_final << "\n";
            for (auto& w : plan.windows) std::cout << to_hex(w.data) << "\n";
        } catch (const std::exception& e) {
            std::cerr << "error: " << c[0] << ": " << e.what() << "\n";
            rc = 1;
        }
    }
    return rc;
}
