#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "pixelcolor/device_info.hpp"
#include "pixelcolor/types.hpp"

namespace pixelcolor {

enum class TextAnimation : uint8_t {
    Static = 0, ScrollLeft = 1, ScrollRight = 2, ScrollUp = 3,
    ScrollDown = 4, Blink = 5, Fade = 6, Snowflake = 7,
};
TextAnimation parse_animation(const std::string& s);  // name or 0..7

struct FontConfig {
    std::string path;               // empty => built-in Unifont
    std::string name = "UNIFONT";
    std::optional<int> font_size;
    int offset_x = 0, offset_y = 0;
    int pixel_threshold = 128;
    bool var_width = false;

    // "UNIFONT" | "/path/font.ttf" | "path=/x.ttf,font_size=12,offset=1;2,var_width=true"
    static FontConfig from_string(const std::string& s);
    std::string resolved_path() const;  // resolves the built-in font location
};

// Emoji images (Twemoji PNGs). The Python lib downloads from a CDN and caches in
// ~/.cache/pypixelcolor/emojis/<codepoint>.png. Here the source is pluggable: return the PNG
// bytes for a key like "1f600", or nullopt if unavailable.
using EmojiProvider = std::function<std::optional<Bytes>(const std::string& codepoint_key)>;
EmojiProvider directory_emoji_provider(const std::string& dir);  // reads <dir>/<key>.png
EmojiProvider default_emoji_provider();                          // ~/.cache/pypixelcolor/emojis
void set_emoji_provider(EmojiProvider p);                        // global override

struct TextOptions {
    int rainbow_mode = 0;                         // 0..9
    TextAnimation animation = TextAnimation::Static;
    int save_slot = 0;                            // 0..255
    int speed = 80;                               // 0..100
    std::string color = "ffffff";
    std::optional<std::string> bg_color;
    FontConfig font{};
    std::optional<int> char_height;               // auto from device if unset
};

// Throws std::invalid_argument / std::runtime_error like the Python version raises ValueError.
SendPlan send_text(const std::string& utf8_text, const TextOptions& opt, const DeviceInfo* di);

// ---- internals exposed for testing ----
namespace detail {
struct GrayImage {
    int w = 0, h = 0;
    std::vector<uint8_t> px;
    uint8_t at(int x, int y) const { return px[size_t(y) * w + x]; }
};
struct RenderContext {
    int char_height;
    std::string font_path;
    int font_size;
    int off_x, off_y;
    int pixel_threshold;
};
// Returns false if the glyph could not be rendered. `width` = slot width (8/16 or 16/32).
bool char_to_hex(char32_t cp, const RenderContext& ctx, Bytes& out, int& width);
Bytes encode_char_img(const GrayImage& img);
std::vector<GrayImage> render_text_segment_to_chunks(const std::u32string& text,
                                                     const RenderContext& ctx, int chunk_width);
}  // namespace detail

}  // namespace pixelcolor
