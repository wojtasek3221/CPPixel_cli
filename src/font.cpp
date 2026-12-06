#include "font.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H

#ifdef PIXELCOLOR_HAVE_HARFBUZZ
#include <hb-ft.h>
#include <hb.h>
#endif

#include <algorithm>
#include <map>
#include <mutex>
#include <stdexcept>

namespace pixelcolor::detail {

namespace {
std::mutex g_mu;  // FreeType faces are not thread-safe; serialise all access
FT_Library lib() {
    static FT_Library l = [] {
        FT_Library x = nullptr;
        if (FT_Init_FreeType(&x)) throw std::runtime_error("FreeType init failed");
        return x;
    }();
    return l;
}
inline int pixel(long v26_6) { return int((v26_6 + 32) >> 6); }  // PIL's PIXEL()
}  // namespace

struct Font::Impl {
    FT_Face face = nullptr;
    int baseline = 0;
#ifdef PIXELCOLOR_HAVE_HARFBUZZ
    hb_font_t* hb = nullptr;
#endif
};

// One positioned glyph, all in 26.6 units (like Pillow's glyph_info).
struct Positioned {
    FT_UInt index;
    long x_advance, x_offset, y_offset;
};

Font::~Font() {
    if (!impl_) return;
#ifdef PIXELCOLOR_HAVE_HARFBUZZ
    if (impl_->hb) hb_font_destroy(impl_->hb);
#endif
    if (impl_->face) FT_Done_Face(impl_->face);
}

std::shared_ptr<Font> Font::get(const std::string& path, int size) {
    static std::map<std::pair<std::string, int>, std::shared_ptr<Font>> cache;
    std::lock_guard<std::mutex> lk(g_mu);
    auto key = std::make_pair(path, size);
    if (auto it = cache.find(key); it != cache.end()) return it->second;

    std::shared_ptr<Font> f(new Font);
    f->impl_ = std::make_unique<Impl>();
    if (FT_New_Face(lib(), path.c_str(), 0, &f->impl_->face))
        throw std::runtime_error("Cannot open font file: " + path);
    if (FT_Set_Char_Size(f->impl_->face, 0, FT_F26Dot6(size) * 64, 0, 0))
        throw std::runtime_error("Cannot set font size");
    f->impl_->baseline = pixel(f->impl_->face->size->metrics.ascender);
#ifdef PIXELCOLOR_HAVE_HARFBUZZ
    f->impl_->hb = hb_ft_font_create_referenced(f->impl_->face);
    hb_ft_font_set_load_flags(f->impl_->hb, FT_LOAD_DEFAULT);
#endif
    cache[key] = f;
    return f;
}


// Text layout. With HarfBuzz this reproduces what Pillow's default Raqm engine does (GSUB/GPOS
// shaping, script itemisation, zero-width/default-ignorable handling). Without it we fall back to
// plain FreeType advances (Pillow's "basic" layout).
static std::vector<Positioned> layout(const Font::Impl& im, const std::u32string& text) {
    std::vector<Positioned> out;
#ifdef PIXELCOLOR_HAVE_HARFBUZZ
    hb_unicode_funcs_t* uf = hb_unicode_funcs_get_default();
    size_t i = 0;
    while (i < text.size()) {
        // script run: Common/Inherited code points join the surrounding run
        hb_script_t run = HB_SCRIPT_COMMON;
        bool strong = false;  // run contains a letter (only letters are "strong" for the bidi algorithm)
        size_t j = i;
        for (; j < text.size(); ++j) {
            hb_script_t s = hb_unicode_script(uf, text[j]);
            if (s == HB_SCRIPT_COMMON || s == HB_SCRIPT_INHERITED) continue;
            if (run == HB_SCRIPT_COMMON) run = s;
            else if (s != run) break;
            switch (hb_unicode_general_category(uf, text[j])) {
                case HB_UNICODE_GENERAL_CATEGORY_UPPERCASE_LETTER:
                case HB_UNICODE_GENERAL_CATEGORY_LOWERCASE_LETTER:
                case HB_UNICODE_GENERAL_CATEGORY_TITLECASE_LETTER:
                case HB_UNICODE_GENERAL_CATEGORY_MODIFIER_LETTER:
                case HB_UNICODE_GENERAL_CATEGORY_OTHER_LETTER: strong = true; break;
                default: break;
            }
        }
        hb_buffer_t* buf = hb_buffer_create();
        hb_buffer_add_utf32(buf, reinterpret_cast<const uint32_t*>(text.data()) + i, int(j - i), 0, int(j - i));
        // No FriBidi here: a run is right-to-left only if its script is RTL *and* it has a strong letter.
        hb_direction_t dir = strong ? hb_script_get_horizontal_direction(run) : HB_DIRECTION_LTR;
        hb_buffer_set_direction(buf, dir == HB_DIRECTION_INVALID ? HB_DIRECTION_LTR : dir);
        hb_buffer_set_script(buf, run);
        // Raqm marks every run as a text boundary; this makes HarfBuzz insert a dotted circle in front
        // of a stand-alone combining mark, which is what Pillow ends up rendering.
        hb_buffer_set_flags(buf, hb_buffer_flags_t(HB_BUFFER_FLAG_BOT | HB_BUFFER_FLAG_EOT));
        hb_shape(im.hb, buf, nullptr, 0);
        unsigned n;
        hb_glyph_info_t* gi = hb_buffer_get_glyph_infos(buf, &n);
        hb_glyph_position_t* gp = hb_buffer_get_glyph_positions(buf, &n);
        for (unsigned k = 0; k < n; ++k) out.push_back({gi[k].codepoint, gp[k].x_advance, gp[k].x_offset, gp[k].y_offset});
        hb_buffer_destroy(buf);
        i = j;
    }
#else
    for (char32_t cp : text) {
        FT_UInt gi = FT_Get_Char_Index(im.face, cp);
        long adv = 0;
        if (!FT_Load_Glyph(im.face, gi, FT_LOAD_DEFAULT)) adv = im.face->glyph->advance.x;
        out.push_back({gi, adv, 0, 0});
    }
#endif
    return out;
}

GrayImage Font::draw(const std::u32string& text, int w, int h, int ox, int oy) const {
    std::lock_guard<std::mutex> lk(g_mu);
    GrayImage img;
    img.w = w;
    img.h = h;
    img.px.assign(size_t(w) * h, 0);
    FT_Face face = impl_->face;
    long pen = 0;
    for (const Positioned& g : layout(*impl_, text)) {
        if (FT_Load_Glyph(face, g.index, FT_LOAD_DEFAULT) || FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL)) {
            pen += g.x_advance;
            continue;
        }
        FT_GlyphSlot s = face->glyph;
        int gx = pixel(pen + g.x_offset) + s->bitmap_left + ox;
        int gy = impl_->baseline - s->bitmap_top - pixel(g.y_offset) + oy;
        for (unsigned r = 0; r < s->bitmap.rows; ++r) {
            int y = gy + int(r);
            if (y < 0 || y >= h) continue;
            for (unsigned c = 0; c < s->bitmap.width; ++c) {
                int x = gx + int(c);
                if (x < 0 || x >= w) continue;
                uint8_t v;
                const uint8_t* row = s->bitmap.buffer + long(r) * s->bitmap.pitch;
                if (s->bitmap.pixel_mode == FT_PIXEL_MODE_MONO) v = (row[c >> 3] & (0x80 >> (c & 7))) ? 255 : 0;
                else v = row[c];
                uint8_t& d = img.px[size_t(y) * w + x];
                d = std::max(d, v);
            }
        }
        pen += g.x_advance;
    }
    return img;
}

int Font::bbox_width(const std::u32string& text) const {
    std::lock_guard<std::mutex> lk(g_mu);
    FT_Face face = impl_->face;
    long pen = 0;
    int xmin = 0, xmax = 0;
    for (const Positioned& g : layout(*impl_, text)) {
        if (!FT_Load_Glyph(face, g.index, FT_LOAD_DEFAULT) && !FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL)) {
            FT_GlyphSlot s = face->glyph;
            int gx = pixel(pen + g.x_offset) + s->bitmap_left;
            if (s->bitmap.width) {
                xmin = std::min(xmin, gx);
                xmax = std::max(xmax, gx + int(s->bitmap.width));
            }
        }
        pen += g.x_advance;
        xmax = std::max(xmax, pixel(pen));
    }
    return xmax - xmin;
}

}  // namespace pixelcolor::detail
