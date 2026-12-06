#include "pixelcolor/text.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <regex>
#include <sstream>
#include <stdexcept>

#include "font.hpp"
#include "imgutil.hpp"
#include "unicode_util.hpp"

#ifndef PIXELCOLOR_DEFAULT_FONT
#define PIXELCOLOR_DEFAULT_FONT "fonts/unifont.otf"
#endif

namespace pixelcolor {

using std::invalid_argument;

// ------------------------------------------------------------------ models / fonts

TextAnimation parse_animation(const std::string& in) {
    std::string c;
    for (char ch : in) c.push_back(ch == '-' ? '_' : char(std::toupper((unsigned char)ch)));
    static const std::pair<const char*, TextAnimation> names[] = {
        {"STATIC", TextAnimation::Static},       {"SCROLL_LEFT", TextAnimation::ScrollLeft},
        {"SCROLL_RIGHT", TextAnimation::ScrollRight}, {"SCROLL_UP", TextAnimation::ScrollUp},
        {"SCROLL_DOWN", TextAnimation::ScrollDown}, {"BLINK", TextAnimation::Blink},
        {"FADE", TextAnimation::Fade},           {"SNOWFLAKE", TextAnimation::Snowflake}};
    for (auto& n : names)
        if (c == n.first) return n.second;
    if (!c.empty() && std::all_of(c.begin(), c.end(), ::isdigit)) {
        int v = std::stoi(c);
        if (v >= 0 && v <= 7) return TextAnimation(v);
    }
    throw invalid_argument("Invalid animation: '" + in +
                           "'. Expected integer (0-7) or name (static, scroll_left, scroll_right, scroll_up, "
                           "scroll_down, blink, fade, snowflake).");
}

std::string FontConfig::resolved_path() const {
    if (!path.empty()) return path;
    if (const char* env = std::getenv("PIXELCOLOR_FONT")) return env;
    return PIXELCOLOR_DEFAULT_FONT;
}

FontConfig FontConfig::from_string(const std::string& in) {
    auto trim = [](std::string s) {
        size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    std::string s = trim(in), up;
    for (char c : s) up.push_back(char(std::toupper((unsigned char)c)));
    FontConfig cfg;
    auto from_file = [&](const std::string& p) {
        std::ifstream f(p, std::ios::binary);
        if (!f) throw std::runtime_error("Font file not found: " + p);
        cfg.path = p;
        // name = file stem
        size_t sl = p.find_last_of("/\\"), dot = p.find_last_of('.');
        size_t b = sl == std::string::npos ? 0 : sl + 1;
        cfg.name = p.substr(b, (dot == std::string::npos || dot < b ? p.size() : dot) - b);
    };
    if (s.empty() || up == "UNIFONT" || up == "DEFAULT") return cfg;
    if (s.find('=') == std::string::npos) {
        from_file(s);
        return cfg;
    }
    std::string file;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t nx = s.find(',', pos);
        std::string item = s.substr(pos, nx == std::string::npos ? std::string::npos : nx - pos);
        pos = nx == std::string::npos ? s.size() + 1 : nx + 1;
        size_t eq = item.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(item.substr(0, eq)), v = trim(item.substr(eq + 1));
        std::transform(k.begin(), k.end(), k.begin(), ::tolower);
        auto as_int = [&] { try { return std::stoi(v); } catch (...) { throw invalid_argument("Invalid value for " + k + ": " + v); } };
        std::string lv = v;
        std::transform(lv.begin(), lv.end(), lv.begin(), ::tolower);
        if (k == "path") file = v;
        else if (k == "name") cfg.name = v;
        else if (k == "font_size") cfg.font_size = as_int();
        else if (k == "pixel_threshold") cfg.pixel_threshold = as_int();
        else if (k == "var_width") cfg.var_width = (lv == "true" || lv == "1");
        else if (k == "offset") {
            // "1;2" / "1:2" / "(1;2)"  (a comma would be split by the option parser, as in Python)
            std::string t;
            for (char c : v) t.push_back((c == ';' || c == ':') ? ',' : c);
            t.erase(std::remove_if(t.begin(), t.end(), [](char c) { return c == '(' || c == ')' || c == '[' || c == ']' || c == ' '; }), t.end());
            size_t cm = t.find(',');
            if (cm == std::string::npos) throw invalid_argument("offset needs two values, e.g. offset=1;2");
            cfg.offset_x = std::stoi(t.substr(0, cm));
            cfg.offset_y = std::stoi(t.substr(cm + 1));
        } else throw invalid_argument("Unknown font option: " + k);
    }
    if (!file.empty()) {
        FontConfig base = cfg;
        from_file(file);
        cfg.name = base.name == "UNIFONT" ? cfg.name : base.name;
        cfg.font_size = base.font_size;
        cfg.offset_x = base.offset_x;
        cfg.offset_y = base.offset_y;
        cfg.pixel_threshold = base.pixel_threshold;
        cfg.var_width = base.var_width;
    }
    return cfg;
}

// ------------------------------------------------------------------ emoji provider

namespace {
std::mutex g_emoji_mu;
EmojiProvider g_emoji;
}  // namespace

EmojiProvider directory_emoji_provider(const std::string& dir) {
    return [dir](const std::string& key) -> std::optional<Bytes> {
        std::ifstream f(dir + "/" + key + ".png", std::ios::binary);
        if (!f) return std::nullopt;
        return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
}

EmojiProvider default_emoji_provider() {
    const char* home = std::getenv("HOME");
    if (!home) home = std::getenv("USERPROFILE");
    return directory_emoji_provider(std::string(home ? home : ".") + "/.cache/pypixelcolor/emojis");
}

void set_emoji_provider(EmojiProvider p) {
    std::lock_guard<std::mutex> lk(g_emoji_mu);
    g_emoji = std::move(p);
}

static EmojiProvider current_emoji_provider() {
    std::lock_guard<std::mutex> lk(g_emoji_mu);
    return g_emoji ? g_emoji : default_emoji_provider();
}

// ------------------------------------------------------------------ rendering

namespace detail {

static uint8_t thresh(uint8_t p, int t) { return p > t ? 255 : 0; }

static void apply_threshold(GrayImage& g, int t) {
    for (auto& p : g.px) p = thresh(p, t);
}

// image_processing.py::encode_char_img followed by encoding.py::_logic_reverse_bits_order_bytes:
// rows are packed LSB-first (pixel x -> bit x%8 of byte x/8), padded to 1/2/3/4 bytes per row.
Bytes encode_char_img(const GrayImage& img) {
    int w = img.w;
    int bytes_per_row = w <= 8 ? 1 : w <= 16 ? 2 : w <= 24 ? 3 : 4;
    Bytes out;
    out.reserve(size_t(bytes_per_row) * img.h);
    for (int y = 0; y < img.h; ++y) {
        for (int b = 0; b < bytes_per_row; ++b) {
            uint8_t v = 0;
            for (int i = 0; i < 8; ++i) {
                int x = b * 8 + i;
                if (x < w && x < 32 && img.at(x, y) > 0) v |= uint8_t(1 << i);
            }
            out.push_back(v);
        }
    }
    return out;
}

// Pillow quirks reproduced from the Python behaviour (Raqm layout engine):
//  * these code points make raqm_layout() fail, so Python logs an error and emits no block;
//  * "\n" is routed through ImageDraw's multiline path and draws nothing (blank half-width cell).
static bool raqm_rejects(char32_t cp) {
    return cp == 0x0D || cp == 0x1C || cp == 0x1D || cp == 0x1E || cp == 0x85 || cp == 0x2029;
}

bool char_to_hex(char32_t cp, const RenderContext& ctx, Bytes& out, int& width) {
    try {
        if (raqm_rejects(cp)) return false;
        if (cp == 0x0A) {
            bool is32 = ctx.char_height >= 32;
            GrayImage blank;
            blank.w = is32 ? 16 : 8;
            blank.h = ctx.char_height;
            blank.px.assign(size_t(blank.w) * blank.h, 0);
            out = encode_char_img(blank);
            width = blank.w;
            return true;
        }
        auto font = Font::get(ctx.font_path, ctx.font_size);
        int text_width = font->bbox_width(std::u32string(1, cp));
        bool is32 = ctx.char_height >= 32;
        int half = is32 ? 16 : 8, full = is32 ? 32 : 16;
        bool wide = east_asian_wide(cp) || text_width > int(half * 1.25);
        int slot = wide ? full : half;
        GrayImage img = font->draw(std::u32string(1, cp), slot, ctx.char_height, ctx.off_x, ctx.off_y);
        apply_threshold(img, ctx.pixel_threshold);
        out = encode_char_img(img);
        width = slot;
        return true;
    } catch (...) {
        return false;
    }
}

std::vector<GrayImage> render_text_segment_to_chunks(const std::u32string& text, const RenderContext& ctx,
                                                     int chunk_width) {
    auto font = Font::get(ctx.font_path, ctx.font_size);
    for (char32_t c : text)
        if (raqm_rejects(c)) throw std::runtime_error("raqm_layout() failed");
    GrayImage img = font->draw(text, 1000, ctx.char_height, ctx.off_x, ctx.off_y);
    apply_threshold(img, ctx.pixel_threshold);
    int tw = font->bbox_width(text) + 4;  // crop((0,0,w+4,h)), zero padded beyond the 1000px canvas
    std::vector<GrayImage> chunks;
    for (int x0 = 0; x0 < tw; x0 += chunk_width) {
        GrayImage c;
        c.w = chunk_width;
        c.h = ctx.char_height;
        c.px.assign(size_t(c.w) * c.h, 0);
        for (int y = 0; y < c.h; ++y)
            for (int x = 0; x < chunk_width; ++x) {
                int sx = x0 + x;
                if (sx < tw && sx < img.w) c.px[size_t(y) * c.w + x] = img.at(sx, y);
            }
        chunks.push_back(std::move(c));
    }
    return chunks;
}

}  // namespace detail

// ------------------------------------------------------------------ encoding.py

namespace {

using detail::GrayImage;
using detail::RenderContext;

Bytes encode_emoji_block(const Bytes& jpeg, int text_size) {
    Bytes o{uint8_t(text_size >= 32 ? 0x09 : 0x08)};
    put_le16(o, uint32_t(jpeg.size()));
    o.push_back(0x00);
    o.insert(o.end(), jpeg.begin(), jpeg.end());
    return o;
}

Bytes encode_character_block(const Bytes& char_bytes, int text_size, const Bytes& color, int char_width) {
    int is_32 = text_size >= 32 ? 1 : 0;
    int is_wide = char_width > (is_32 ? 16 : 8) ? 1 : 0;
    Bytes o{uint8_t((is_32 << 1) | is_wide)};
    o.insert(o.end(), color.begin(), color.end());
    o.insert(o.end(), char_bytes.begin(), char_bytes.end());
    return o;
}

// image_processing.py::emoji_to_hex
std::optional<Bytes> emoji_to_jpeg(char32_t cp, int size) {
    try {
        char buf[16];
        std::snprintf(buf, sizeof buf, "%x", unsigned(cp));
        auto png = current_emoji_provider()(buf);
        if (!png) return std::nullopt;
        imgutil::Rgba src = imgutil::decode_rgba(*png);
        return imgutil::encode_jpeg_no_jfif(imgutil::resize_lanczos_rgba_on_black(src, size, size), 95);
    } catch (...) {
        return std::nullopt;
    }
}

Bytes parse_hex_color(const std::string& in, const std::string& name) {
    std::string c = in;
    while (!c.empty() && c[0] == '#') c.erase(c.begin());
    try {
        Bytes b = from_hex(c);
        if (b.size() == 3) return b;
    } catch (...) {
        throw invalid_argument("Invalid " + name + " hex: " + in);
    }
    throw invalid_argument(name + " must be 3 bytes (6 hex chars), e.g. 'ffffff'");
}

// color_utils.py
const std::regex& color_token_re() {
    static const std::regex re(R"(\[#?([0-9a-fA-F]{6})\]|(\[/(?:color|#)?\]))");
    return re;
}

bool has_color_tags(const std::string& t) { return std::regex_search(t, color_token_re()); }
std::string strip_color_tags(const std::string& t) { return std::regex_replace(t, color_token_re(), ""); }

void parse_colored_text(const std::string& raw, const std::string& default_color, std::u32string& text,
                        std::vector<std::string>& colors) {
    std::string def = default_color;
    while (!def.empty() && def[0] == '#') def.erase(def.begin());
    std::transform(def.begin(), def.end(), def.begin(), ::tolower);
    if (def.size() != 6) def = "ffffff";
    std::vector<std::string> stack{def};
    size_t last = 0;
    auto add = [&](const std::string& chunk) {
        for (char32_t c : utf8_decode(chunk)) {
            text.push_back(c);
            colors.push_back(stack.back());
        }
    };
    for (auto it = std::sregex_iterator(raw.begin(), raw.end(), color_token_re()); it != std::sregex_iterator(); ++it) {
        size_t s = it->position(), e = s + it->length();
        if (s > last) add(raw.substr(last, s - last));
        if ((*it)[1].matched) {
            std::string h = (*it)[1].str();
            std::transform(h.begin(), h.end(), h.begin(), ::tolower);
            stack.push_back(h);
        } else if (stack.size() > 1) stack.pop_back();
        last = e;
    }
    if (last < raw.size()) add(raw.substr(last));
}

Bytes encode_text_chunked(const std::u32string& text, const Bytes& color, const RenderContext& ctx, int chunk_width,
                          bool reverse, int& num_items) {
    std::vector<Bytes> items;
    std::u32string cur;
    auto flush_text = [&] {
        if (cur.empty()) return;
        for (auto& chunk : detail::render_text_segment_to_chunks(cur, ctx, chunk_width))
            items.push_back(encode_character_block(detail::encode_char_img(chunk), ctx.char_height, color, chunk.w));
        cur.clear();
    };
    for (char32_t c : text) {
        if (is_emoji(c)) {
            flush_text();
            if (auto j = emoji_to_jpeg(c, ctx.char_height)) items.push_back(encode_emoji_block(*j, ctx.char_height));
        } else cur.push_back(c);
    }
    flush_text();
    if (reverse) std::reverse(items.begin(), items.end());
    Bytes out;
    for (auto& i : items) out.insert(out.end(), i.begin(), i.end());
    num_items = int(items.size());
    return out;
}

Bytes encode_text(const std::u32string& text_in, const Bytes& color, const RenderContext& ctx, bool reverse,
                  const std::vector<std::string>* char_colors) {
    std::u32string text = text_in;
    std::vector<Bytes> colors;
    if (char_colors) {
        for (auto& c : *char_colors) {
            try {
                Bytes b = from_hex(c);
                colors.push_back(b.size() == 3 ? b : color);
            } catch (...) { colors.push_back(color); }
        }
    }
    if (reverse) {
        std::reverse(text.begin(), text.end());
        std::reverse(colors.begin(), colors.end());
    }
    Bytes out;
    for (size_t i = 0; i < text.size(); ++i) {
        const Bytes& cc = (char_colors && i < colors.size()) ? colors[i] : color;
        if (is_emoji(text[i])) {
            if (auto j = emoji_to_jpeg(text[i], ctx.char_height)) {
                Bytes b = encode_emoji_block(*j, ctx.char_height);
                out.insert(out.end(), b.begin(), b.end());
            }
        } else {
            Bytes cb;
            int w = 0;
            if (detail::char_to_hex(text[i], ctx, cb, w)) {
                Bytes b = encode_character_block(cb, ctx.char_height, cc, w);
                out.insert(out.end(), b.begin(), b.end());
            }
        }
    }
    return out;
}

SendPlan build_text_send_plan(const Bytes& payload, int save_slot) {
    uint32_t crc = crc32(payload);
    SendPlan plan;
    plan.id = "send_text";  // default AckPolicy (per window + final), like Python
    const size_t window_size = 12 * 1024;
    int idx = 0;
    for (size_t pos = 0; pos < payload.size(); pos += window_size, ++idx) {
        size_t end = std::min(pos + window_size, payload.size());
        Bytes frame{0x00, 0x01, uint8_t(idx == 0 ? 0x00 : 0x02)};
        put_le32(frame, uint32_t(payload.size()));
        put_le32(frame, crc);
        frame.push_back(0x00);
        frame.push_back(uint8_t(save_slot & 0xFF));
        frame.insert(frame.end(), payload.begin() + pos, payload.begin() + end);
        Bytes msg;
        put_le16(msg, uint32_t(frame.size() + 2));
        msg.insert(msg.end(), frame.begin(), frame.end());
        plan.windows.push_back(Window{std::move(msg), true});
    }
    return plan;
}

}  // namespace

SendPlan send_text(const std::string& text, const TextOptions& opt, const DeviceInfo* di) {
    TextAnimation anim = opt.animation;
    const FontConfig& font = opt.font;

    int char_height;
    if (opt.char_height) char_height = *opt.char_height;
    else if (di) char_height = di->height <= 20 ? 16 : di->height;
    else throw invalid_argument("char_height must be specified if device_info is not provided");

    RenderContext ctx{char_height, font.resolved_path(), font.font_size.value_or(char_height), font.offset_x,
                      font.offset_y, font.pixel_threshold};

    std::u32string clean;
    std::vector<std::string> char_colors;
    bool have_char_colors = false;
    if (font.var_width) {
        clean = utf8_decode(has_color_tags(text) ? strip_color_tags(text) : text);
    } else {
        parse_colored_text(text, opt.color, clean, char_colors);
        have_char_colors = true;
    }

    Bytes color = parse_hex_color(opt.color, "Color");
    std::optional<Bytes> bg;
    if (opt.bg_color) bg = parse_hex_color(*opt.bg_color, "Background color");

    struct Check { long v, lo, hi; const char* name; };
    for (Check c : {Check{opt.rainbow_mode, 0, 9, "Rainbow mode"}, Check{opt.save_slot, 0, 255, "Save slot"},
                    Check{opt.speed, 0, 100, "Speed"}, Check{long(clean.size()), 1, 500, "Text length"},
                    Check{char_height, 1, 128, "Char height"}})
        if (c.v < c.lo || c.v > c.hi)
            throw invalid_argument(std::string(c.name) + " must be between " + std::to_string(c.lo) + " and " +
                                   std::to_string(c.hi) + " (got " + std::to_string(c.v) + ")");

    if (di && (di->height != 32 || di->width != 32) &&
        (anim == TextAnimation::ScrollUp || anim == TextAnimation::ScrollDown))
        throw invalid_argument("This animation is not supported with this font on non-32x32 devices.");

    bool rtl = anim == TextAnimation::ScrollRight;
    Bytes chars;
    int num_chars;
    if (font.var_width) {
        int chunk_width = char_height <= 20 ? 8 : 16;
        chars = encode_text_chunked(clean, color, ctx, chunk_width, rtl, num_chars);
    } else {
        chars = encode_text(clean, color, ctx, rtl, have_char_colors ? &char_colors : nullptr);
        num_chars = int(clean.size());
    }
    if (num_chars > 255)  // Python: bytes([num_chars]) raises ValueError
        throw invalid_argument("Too many characters/blocks (" + std::to_string(num_chars) + "); the protocol allows at most 255");

    // 13-byte properties header
    Bytes props{0x00, 0x01, 0x01, uint8_t(anim), uint8_t(opt.speed), uint8_t(opt.rainbow_mode)};
    props.insert(props.end(), color.begin(), color.end());
    if (bg) {
        props.push_back(0x01);
        props.insert(props.end(), bg->begin(), bg->end());
    } else {
        props.insert(props.end(), {0, 0, 0, 0});
    }

    Bytes payload{uint8_t(num_chars)};
    payload.insert(payload.end(), props.begin(), props.end());
    payload.insert(payload.end(), chars.begin(), chars.end());
    return build_text_send_plan(payload, opt.save_slot);
}

}  // namespace pixelcolor
