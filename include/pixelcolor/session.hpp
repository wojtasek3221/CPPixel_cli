// BLE session logic (lib/device_session.py + lib/transport/*), backend-agnostic and synchronous.
//
// You supply an IBleTransport for your platform (Qt Bluetooth, SimpleBLE, BlueZ, CoreBluetooth...).
// The transport must already be connected to the device; it only has to
//   1. write bytes to characteristic kWriteUuid *with response*, and
//   2. deliver notifications from kNotifyUuid to the handler (enable notifications itself).
#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>

#include "pixelcolor/commands.hpp"
#include "pixelcolor/device_info.hpp"
#include "pixelcolor/types.hpp"

namespace pixelcolor {

class IBleTransport {
public:
    virtual ~IBleTransport() = default;
    // Blocking GATT write-with-response to kWriteUuid. Throw on failure.
    virtual void write(const Bytes& chunk) = 0;
    // Install the handler for kNotifyUuid notifications (may be called from any thread).
    virtual void set_notify_handler(std::function<void(const Bytes&)> handler) = 0;
};

struct CommandResult {
    bool success = true;
    std::optional<DeviceInfo> device_info;  // only for the handshake
    std::string message;
    explicit operator bool() const { return success; }
};

// Thrown when the device does not acknowledge in time ("cur12k_no_answer" in Python).
struct NoAckError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class Session {
public:
    explicit Session(std::shared_ptr<IBleTransport> t,
                     std::chrono::milliseconds ack_timeout = std::chrono::seconds(8));

    // Installs the notify handler and performs the device-info handshake.
    // Throws std::runtime_error if the device does not answer.
    const DeviceInfo& start();

    const DeviceInfo& device_info() const;  // throws if start() was not called

    // Sends a plan: chunk -> write, waits for window/final ACKs per the plan's policy.
    CommandResult execute(const SendPlan& plan);

    // Builds the named command (with device_info injected) and executes it.
    CommandResult run(const std::string& name, const CommandArgs& args);

private:
    void on_notify(const Bytes& data);

    std::shared_ptr<IBleTransport> transport_;
    std::chrono::milliseconds ack_timeout_;
    std::optional<DeviceInfo> info_;

    std::mutex mu_;
    std::condition_variable cv_;
    bool window_ack_ = false, all_ack_ = false;
    bool capturing_ = false;
    std::optional<Bytes> response_;
};

}  // namespace pixelcolor
