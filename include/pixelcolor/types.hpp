// pixelcolor - C++ port of pypixelcolor 0.5.0 (iPixel Color BLE LED matrices)
// Core value types shared by every module.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pixelcolor {

using Bytes = std::vector<uint8_t>;

// GATT characteristics used by the device (lib/constants.py)
inline constexpr const char* kWriteUuid  = "0000fa02-0000-1000-8000-00805f9b34fb";
inline constexpr const char* kNotifyUuid = "0000fa03-0000-1000-8000-00805f9b34fb";

// One unit of data that is written to the device and (optionally) ACKed.
struct Window {
    Bytes data;
    bool requires_ack = true;
};

struct AckPolicy {
    bool ack_per_window = true;
    bool ack_final = true;
};

// Mirrors lib/transport/send_plan.py::SendPlan
struct SendPlan {
    std::string id;
    std::vector<Window> windows;
    size_t chunk_size = 244;          // max bytes per GATT write
    size_t window_size = 12 * 1024;   // payload bytes per window (images/text)
    AckPolicy ack_policy{};
    bool expects_response = false;    // capture the first notification as response
};

SendPlan single_window_plan(const std::string& id, Bytes data, bool requires_ack = true);

uint32_t crc32(const uint8_t* data, size_t len);
inline uint32_t crc32(const Bytes& b) { return crc32(b.data(), b.size()); }

inline void put_le16(Bytes& out, uint32_t v) {
    out.push_back(v & 0xFF);
    out.push_back((v >> 8) & 0xFF);
}
inline void put_le32(Bytes& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back((v >> (8 * i)) & 0xFF);
}

std::string to_hex(const Bytes& b);
Bytes from_hex(const std::string& s);  // throws std::invalid_argument

}  // namespace pixelcolor
