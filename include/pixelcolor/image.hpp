#pragma once

#include <string>

#include "pixelcolor/device_info.hpp"
#include "pixelcolor/types.hpp"

namespace pixelcolor {

enum class ResizeMethod { Crop, Fit };
ResizeMethod parse_resize_method(const std::string& s);  // "crop" | "fit"

// Supported input: PNG, GIF (animated), JPEG, BMP (decoded with stb_image).
// WebP / TIFF / HEIC are not supported in this port (Pillow handles those in Python).
//
// If `di` is given, the image is flattened on black and resized to the panel (like Python);
// otherwise the (PNG/GIF) bytes are sent untouched.
SendPlan send_image(const std::string& path, ResizeMethod m = ResizeMethod::Crop,
                    const DeviceInfo* di = nullptr, int save_slot = 0);
SendPlan send_image_bytes(const Bytes& file, const std::string& extension,
                          ResizeMethod m = ResizeMethod::Crop, const DeviceInfo* di = nullptr,
                          int save_slot = 0, const std::string& plan_name = "send_image");
SendPlan send_image_hex(const std::string& hex, const std::string& extension,
                        ResizeMethod m = ResizeMethod::Crop, const DeviceInfo* di = nullptr,
                        int save_slot = 0);

// Exposed for tests: builds the transport windows for an already-prepared PNG/GIF file.
SendPlan build_image_send_plan(const Bytes& file_bytes, bool is_gif, const std::string& plan_name,
                               int save_slot);

}  // namespace pixelcolor
