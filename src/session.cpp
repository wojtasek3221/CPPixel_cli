#include "pixelcolor/session.hpp"

#include <algorithm>

namespace pixelcolor {

Session::Session(std::shared_ptr<IBleTransport> t, std::chrono::milliseconds ack_timeout)
    : transport_(std::move(t)), ack_timeout_(ack_timeout) {}

const DeviceInfo& Session::device_info() const {
    if (!info_) throw std::runtime_error("Device info not available. Call start() first.");
    return *info_;
}

// Notify frames: 05 xx xx xx CODE -> CODE 0/1: window ACK, CODE 3: window + final ACK.
// (lib/transport/ack_manager.py). While a response is being captured (handshake),
// the first notification is stored instead, like send_plan() does in Python.
void Session::on_notify(const Bytes& data) {
    if (data.empty()) return;
    std::lock_guard<std::mutex> lk(mu_);
    if (capturing_) {
        if (!response_) response_ = data;
        cv_.notify_all();
        return;
    }
    if (data[0] == 0x05 && data.size() > 4) {
        if (data[4] == 0 || data[4] == 1) {
            window_ack_ = true;
        } else if (data[4] == 3) {
            window_ack_ = true;
            all_ack_ = true;
        }
        cv_.notify_all();
    }
}

const DeviceInfo& Session::start() {
    transport_->set_notify_handler([this](const Bytes& b) { on_notify(b); });

    SendPlan plan = single_window_plan("get_device_info_internal", build_get_device_info_command(), false);
    plan.expects_response = true;
    CommandResult r = execute(plan);
    if (!r.device_info) throw std::runtime_error("Failed to retrieve device info");
    info_ = r.device_info;
    return *info_;
}

CommandResult Session::execute(const SendPlan& plan) {
    if (plan.expects_response) {
        std::lock_guard<std::mutex> lk(mu_);
        capturing_ = true;
        response_.reset();
    }
    struct Restore {
        Session* s;
        bool on;
        ~Restore() {
            if (on) {
                std::lock_guard<std::mutex> lk(s->mu_);
                s->capturing_ = false;
            }
        }
    } restore{this, plan.expects_response};

    auto wait_flag = [&](bool Session::*flag, const char* what) {
        std::unique_lock<std::mutex> lk(mu_);
        if (!cv_.wait_for(lk, ack_timeout_, [&] { return this->*flag; }))
            throw NoAckError(std::string("cur12k_no_answer: no ") + what + " from device");
    };

    for (const Window& w : plan.windows) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            window_ack_ = all_ack_ = false;
        }
        for (size_t pos = 0; pos < w.data.size(); pos += plan.chunk_size) {
            size_t end = std::min(pos + plan.chunk_size, w.data.size());
            transport_->write(Bytes(w.data.begin() + pos, w.data.begin() + end));
        }
        if (plan.ack_policy.ack_per_window && w.requires_ack) wait_flag(&Session::window_ack_, "ack");
    }
    if (plan.ack_policy.ack_final) wait_flag(&Session::all_ack_, "final ack");

    if (plan.expects_response) {
        std::unique_lock<std::mutex> lk(mu_);
        if (!cv_.wait_for(lk, ack_timeout_, [&] { return response_.has_value(); })) {
            CommandResult r;
            r.success = false;
            r.message = "Timeout waiting for response";
            return r;
        }
        CommandResult r;
        r.device_info = parse_device_info(*response_);
        return r;
    }
    return CommandResult{};
}

CommandResult Session::run(const std::string& name, const CommandArgs& args) {
    const DeviceInfo* di = info_ ? &*info_ : nullptr;
    return execute(build_command(name, args, di));
}

}  // namespace pixelcolor
