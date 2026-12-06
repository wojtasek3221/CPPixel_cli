// Linux BlueZ backend for IBleTransport (talks to bluetoothd over the system D-Bus via GDBus).
// Build with -DPIXELCOLOR_BLUEZ=ON (needs glib/gio: libglib2.0-dev).
#pragma once

#include <chrono>
#include <memory>
#include <string>

#include "pixelcolor/session.hpp"

namespace pixelcolor {

class BluezTransport : public IBleTransport {
public:
    // address: "AA:BB:CC:DD:EE:FF". adapter: "hci0".
    // Connects (discovering the device first if BlueZ does not know it yet), waits for GATT service
    // resolution, locates the fa02/fa03 characteristics and starts notifications. Throws std::runtime_error.
    BluezTransport(const std::string& address, const std::string& adapter = "hci0",
                   std::chrono::seconds timeout = std::chrono::seconds(20));
    ~BluezTransport() override;

    void write(const Bytes& chunk) override;
    void set_notify_handler(std::function<void(const Bytes&)> handler) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pixelcolor
