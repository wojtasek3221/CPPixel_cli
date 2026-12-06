#pragma once
#include <string>

#include "pixelcolor/types.hpp"

namespace pixelcolor {

struct DeviceInfo {
    int device_type = 0;
    std::string mcu_version = "unknown";
    std::string wifi_version = "unknown";
    int width = 64;
    int height = 64;
    bool has_wifi = false;
    int password_flag = 255;
    int led_type = 0;

    std::string to_string() const;
};

// Parses the reply to the handshake command. Throws std::invalid_argument if < 5 bytes.
DeviceInfo parse_device_info(const Bytes& response);

// [8,0,1,0x80,hh,mm,ss,0] - same bytes as set_time; the device answers with its info.
Bytes build_get_device_info_command(int hour, int minute, int second);
Bytes build_get_device_info_command();  // uses local time

// Convenience for tests / offline use: build a DeviceInfo for a known LED size.
DeviceInfo make_device_info(int width, int height);

}  // namespace pixelcolor
