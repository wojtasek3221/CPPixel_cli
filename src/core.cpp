#include <array>
#include <ctime>
#include <sstream>
#include <stdexcept>

#include "pixelcolor/device_info.hpp"
#include "pixelcolor/types.hpp"

namespace pixelcolor {

SendPlan single_window_plan(const std::string& id, Bytes data, bool requires_ack) {
    SendPlan p;
    p.id = id;
    p.windows.push_back(Window{std::move(data), requires_ack});
    // Python: AckPolicy(ack_per_window=requires_ack, ack_final=False)
    p.ack_policy.ack_per_window = requires_ack;
    p.ack_policy.ack_final = false;
    return p;
}

static const std::array<uint32_t, 256>& crc_table() {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    return table;
}

uint32_t crc32(const uint8_t* data, size_t len) {
    const auto& t = crc_table();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) c = t[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

std::string to_hex(const Bytes& b) {
    static const char* d = "0123456789abcdef";
    std::string s;
    s.reserve(b.size() * 2);
    for (uint8_t v : b) {
        s.push_back(d[v >> 4]);
        s.push_back(d[v & 15]);
    }
    return s;
}

Bytes from_hex(const std::string& s) {
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        throw std::invalid_argument("invalid hex string");
    };
    if (s.size() % 2) throw std::invalid_argument("odd-length hex string");
    Bytes out;
    out.reserve(s.size() / 2);
    for (size_t i = 0; i < s.size(); i += 2) out.push_back(uint8_t(nib(s[i]) << 4 | nib(s[i + 1])));
    return out;
}

// ---------------------------------------------------------------- device info

namespace {
// lib/device_info.py: device-type byte (128..147) -> LED type
constexpr int kDeviceTypeToLed[20] = {0, 2, 4, 3, 1, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19};
struct Size { int w, h; };
constexpr Size kLedSize[20] = {
    {64, 64}, {96, 16}, {32, 32}, {64, 16}, {32, 16}, {64, 20}, {128, 32}, {144, 16}, {192, 16}, {48, 24},
    {64, 32}, {96, 32}, {128, 32}, {96, 32}, {160, 32}, {192, 32}, {256, 32}, {320, 32}, {384, 32}, {448, 32}};
}  // namespace

DeviceInfo parse_device_info(const Bytes& r) {
    if (r.size() < 5)
        throw std::invalid_argument("Response too short: got " + std::to_string(r.size()) +
                                    " bytes, need at least 5");
    DeviceInfo d;
    d.device_type = r[4];
    d.led_type = (d.device_type >= 128 && d.device_type <= 147) ? kDeviceTypeToLed[d.device_type - 128] : 0;
    d.width = kLedSize[d.led_type].w;
    d.height = kLedSize[d.led_type].h;
    d.password_flag = r.size() >= 11 ? r[10] : 255;
    return d;
}

DeviceInfo make_device_info(int width, int height) {
    DeviceInfo d;
    d.width = width;
    d.height = height;
    for (int i = 0; i < 20; ++i)
        if (kLedSize[i].w == width && kLedSize[i].h == height) {
            d.led_type = i;
            break;
        }
    return d;
}

std::string DeviceInfo::to_string() const {
    std::ostringstream o;
    o << "Device Information:\n"
      << "  Device Type: " << device_type << " (LED Type: " << led_type << ")\n"
      << "  Screen Size: " << width << "x" << height << "\n"
      << "  MCU Version: " << mcu_version << "\n"
      << "  WiFi/BLE Version: " << wifi_version << "\n"
      << "  WiFi Support: " << (has_wifi ? "Yes" : "No") << "\n"
      << "  Password Flag: " << password_flag;
    return o.str();
}

Bytes build_get_device_info_command(int h, int m, int s) {
    return Bytes{8, 0, 1, 0x80, uint8_t(h), uint8_t(m), uint8_t(s), 0};
}

Bytes build_get_device_info_command() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return build_get_device_info_command(tm.tm_hour, tm.tm_min, tm.tm_sec);
}

}  // namespace pixelcolor
