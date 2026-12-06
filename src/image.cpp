#include "pixelcolor/image.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

#include "imgutil.hpp"

namespace pixelcolor {

using std::invalid_argument;

ResizeMethod parse_resize_method(const std::string& s) {
    std::string v;
    for (char c : s) v.push_back(char(std::tolower((unsigned char)c)));
    if (v == "crop") return ResizeMethod::Crop;
    if (v == "fit") return ResizeMethod::Fit;
    throw invalid_argument("'" + s + "' is not a valid ResizeMethod (crop, fit)");
}

// _build_send_plan: split into 12 KiB windows, each wrapped as
//   LEN16 | type(02 png / 03 gif) 00 option | size32 | crc32 | tail(00|02, slot) | payload
SendPlan build_image_send_plan(const Bytes& file, bool is_gif, const std::string& plan_name, int save_slot) {
    Bytes size_le, crc_le;
    put_le32(size_le, uint32_t(file.size()));
    put_le32(crc_le, crc32(file));

    SendPlan plan;
    plan.id = plan_name;  // default AckPolicy: per window + final ACK
    const size_t window_size = 12 * 1024;
    int idx = 0;
    for (size_t pos = 0; pos < file.size(); pos += window_size, ++idx) {
        size_t end = std::min(pos + window_size, file.size());
        uint8_t option = idx == 0 ? 0x00 : 0x02;
        Bytes frame{uint8_t(is_gif ? 0x03 : 0x02), 0x00, option};
        frame.insert(frame.end(), size_le.begin(), size_le.end());
        frame.insert(frame.end(), crc_le.begin(), crc_le.end());
        frame.push_back(is_gif ? 0x02 : 0x00);
        frame.push_back(uint8_t(save_slot & 0xFF));
        frame.insert(frame.end(), file.begin() + pos, file.begin() + end);
        Bytes msg;
        put_le16(msg, uint32_t(2 + frame.size()));
        msg.insert(msg.end(), frame.begin(), frame.end());
        plan.windows.push_back(Window{std::move(msg), true});
    }
    return plan;
}

namespace {

std::string norm_ext(std::string e) {
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (e.empty() || e[0] != '.') e.insert(e.begin(), '.');
    return e;
}

// true if the file is an 8-bit truecolour (RGB, no alpha/palette) PNG - i.e. PIL mode "RGB"
bool png_is_plain_rgb(const Bytes& f, int& w, int& h) {
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (f.size() < 26 || !std::equal(sig, sig + 8, f.begin())) return false;
    w = (f[16] << 24) | (f[17] << 16) | (f[18] << 8) | f[19];
    h = (f[20] << 24) | (f[21] << 16) | (f[22] << 8) | f[23];
    return f[24] == 8 && f[25] == 2;
}

imgutil::Rgb resize_to_panel(const imgutil::Rgb& in, int tw, int th, ResizeMethod m) {
    if (in.w == tw && in.h == th) return in;
    return m == ResizeMethod::Fit ? imgutil::resize_fit(in, tw, th) : imgutil::resize_crop(in, tw, th);
}

}  // namespace

SendPlan send_image_bytes(const Bytes& in, const std::string& extension, ResizeMethod m, const DeviceInfo* di,
                          int save_slot, const std::string& plan_name) {
    const std::string ext = norm_ext(extension);
    const bool is_gif = ext == ".gif";
    if (ext == ".webp" || ext == ".tiff" || ext == ".heic" || ext == ".heif")
        throw std::runtime_error("Image format " + ext + " is not supported by this C++ port (PNG, GIF, JPEG, BMP only)");
    if (ext != ".png" && ext != ".gif" && ext != ".jpg" && ext != ".jpeg" && ext != ".bmp")
        throw invalid_argument("Unsupported image extension: " + ext);
    if (save_slot < 0 || save_slot > 255) throw invalid_argument("Save slot must be between 0 and 255");

    Bytes file = in;
    // _process_loaded_bytes: non-PNG/GIF formats are converted to PNG first
    if (!is_gif && ext != ".png") file = imgutil::encode_png(imgutil::flatten_on_black(imgutil::decode_rgba(in)));

    if (di) {
        const int tw = di->width, th = di->height;
        if (is_gif) {
            // GIFs are always re-encoded (frames normalised, resized, 256-colour palette)
            auto frames = imgutil::decode_gif_frames(file);
            std::vector<imgutil::Rgb> out;
            std::vector<int> delays;
            for (auto& f : frames) {
                out.push_back(resize_to_panel(imgutil::flatten_on_black(f.img), tw, th, m));
                delays.push_back(f.delay_ms);
            }
            file = imgutil::encode_gif(out, delays);
        } else {
            int w = 0, h = 0;
            bool pass = png_is_plain_rgb(file, w, h) && w == tw && h == th;
            if (!pass) {
                imgutil::Rgb flat = imgutil::flatten_on_black(imgutil::decode_rgba(file));
                file = imgutil::encode_png(resize_to_panel(flat, tw, th, m));
            }
        }
    }
    return build_image_send_plan(file, is_gif, plan_name, save_slot);
}

SendPlan send_image(const std::string& path, ResizeMethod m, const DeviceInfo* di, int save_slot) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw invalid_argument("File not found: " + path);
    Bytes data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t dot = path.find_last_of('.');
    std::string ext = dot == std::string::npos ? "" : path.substr(dot);
    return send_image_bytes(data, ext, m, di, save_slot, "send_image");
}

SendPlan send_image_hex(const std::string& hex, const std::string& extension, ResizeMethod m, const DeviceInfo* di,
                        int save_slot) {
    return send_image_bytes(from_hex(hex), extension, m, di, save_slot, "send_image_hex");
}

}  // namespace pixelcolor
