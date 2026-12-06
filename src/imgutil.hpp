// Image helpers replacing what Pillow does in the Python library.
#pragma once

#include <vector>

#include "pixelcolor/types.hpp"

namespace pixelcolor::imgutil {

struct Rgb {  // 8-bit, 3 channels, row-major
    int w = 0, h = 0;
    std::vector<uint8_t> px;
};
struct Rgba {
    int w = 0, h = 0;
    std::vector<uint8_t> px;
};
struct GifFrame {
    Rgba img;
    int delay_ms = 100;
};

// stb_image: PNG/JPEG/BMP/GIF(first frame). Throws std::runtime_error on failure.
Rgba decode_rgba(const Bytes& file);
// Animated GIF -> fully composited frames.
std::vector<GifFrame> decode_gif_frames(const Bytes& file);

// Alpha composite onto black.
Rgb flatten_on_black(const Rgba& in);

// PIL-compatible Lanczos (a=3) separable resize.
Rgb resize_lanczos(const Rgb& in, int new_w, int new_h);
// Premultiplied-alpha Lanczos resize of RGBA, composited on black (what get_emoji_image ends up with).
Rgb resize_lanczos_rgba_on_black(const Rgba& in, int new_w, int new_h);

// Python's _resize_and_crop_image / _resize_and_fit_image
Rgb resize_crop(const Rgb& in, int tw, int th);
Rgb resize_fit(const Rgb& in, int tw, int th);

Bytes encode_png(const Rgb& img);
// Baseline JPEG, quality 95 (4:4:4 like PIL's subsampling=0), JFIF header stripped as in emoji_to_hex.
Bytes encode_jpeg_no_jfif(const Rgb& img, int quality = 95);
// GIF89a, per-frame median-cut palette, infinite loop.
Bytes encode_gif(const std::vector<Rgb>& frames, const std::vector<int>& delays_ms);

}  // namespace pixelcolor::imgutil
