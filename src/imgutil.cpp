#include "imgutil.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#include "stb_image.h"

#ifdef PIXELCOLOR_HAVE_ZLIB
#include <zlib.h>
static unsigned char* pc_zlib_compress(unsigned char* data, int data_len, int* out_len, int /*quality*/) {
    uLongf bound = compressBound(uLong(data_len));
    auto* out = static_cast<unsigned char*>(std::malloc(bound));
    if (!out) return nullptr;
    if (compress2(out, &bound, data, uLong(data_len), 9) != Z_OK) { std::free(out); return nullptr; }
    *out_len = int(bound);
    return out;
}
#define STBIW_ZLIB_COMPRESS pc_zlib_compress
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
namespace pixelcolor::imgutil {

Rgba decode_rgba(const Bytes& f) {
    int w, h, c;
    unsigned char* p = stbi_load_from_memory(f.data(), int(f.size()), &w, &h, &c, 4);
    if (!p) throw std::runtime_error(std::string("Cannot decode image: ") + stbi_failure_reason());
    Rgba o;
    o.w = w;
    o.h = h;
    o.px.assign(p, p + size_t(w) * h * 4);
    stbi_image_free(p);
    return o;
}

std::vector<GifFrame> decode_gif_frames(const Bytes& f) {
    int *delays = nullptr, w, h, z, c;
    unsigned char* p = stbi_load_gif_from_memory(f.data(), int(f.size()), &delays, &w, &h, &z, &c, 4);
    if (!p) throw std::runtime_error(std::string("Cannot decode GIF: ") + stbi_failure_reason());
    std::vector<GifFrame> out(z);
    for (int i = 0; i < z; ++i) {
        out[i].img.w = w;
        out[i].img.h = h;
        out[i].img.px.assign(p + size_t(i) * w * h * 4, p + size_t(i + 1) * w * h * 4);
        out[i].delay_ms = delays ? delays[i] : 100;
    }
    stbi_image_free(p);
    if (delays) stbi_image_free(delays);
    return out;
}

Rgb flatten_on_black(const Rgba& in) {
    Rgb o;
    o.w = in.w;
    o.h = in.h;
    o.px.resize(size_t(in.w) * in.h * 3);
    for (size_t i = 0, n = size_t(in.w) * in.h; i < n; ++i) {
        unsigned a = in.px[i * 4 + 3];
        for (int k = 0; k < 3; ++k) o.px[i * 3 + k] = uint8_t((in.px[i * 4 + k] * a + 127) / 255);
    }
    return o;
}

// ------------------------------------------------------------ Pillow-style Lanczos

namespace {
double lanczos(double x) {
    if (x <= -3.0 || x >= 3.0) return 0.0;
    if (x > -1.19209290e-07 && x < 1.19209290e-07) return 1.0;
    double px = x * M_PI;
    return std::sin(px) / px * std::sin(px / 3.0) / (px / 3.0);
}

struct Coeffs {
    std::vector<int> start, count;
    std::vector<std::vector<double>> w;
};

Coeffs make_coeffs(int in_size, int out_size) {
    double scale = double(in_size) / out_size;
    double filterscale = std::max(scale, 1.0);
    double support = 3.0 * filterscale;
    Coeffs c;
    c.start.resize(out_size);
    c.count.resize(out_size);
    c.w.resize(out_size);
    for (int xx = 0; xx < out_size; ++xx) {
        double center = (xx + 0.5) * scale;
        int xmin = std::max(int(center - support + 0.5), 0);
        int xmax = std::min(int(center + support + 0.5), in_size) - xmin;
        std::vector<double> k(xmax > 0 ? xmax : 0);
        double ww = 0;
        for (int x = 0; x < xmax; ++x) {
            k[x] = lanczos((x + xmin - center + 0.5) / filterscale);
            ww += k[x];
        }
        if (ww != 0) for (auto& v : k) v /= ww;
        c.start[xx] = xmin;
        c.count[xx] = xmax;
        c.w[xx] = std::move(k);
    }
    return c;
}

inline uint8_t clip8(double v) { return uint8_t(std::clamp(int(std::lround(v)), 0, 255)); }

// generic separable resize on interleaved 8-bit data with `ch` channels
std::vector<uint8_t> resize_generic(const std::vector<uint8_t>& src, int iw, int ih, int ch, int ow, int oh) {
    // horizontal pass first (as Pillow), keep intermediate as double to avoid double rounding
    Coeffs ch_x = make_coeffs(iw, ow), ch_y = make_coeffs(ih, oh);
    std::vector<double> tmp(size_t(ow) * ih * ch);
    for (int y = 0; y < ih; ++y)
        for (int x = 0; x < ow; ++x)
            for (int k = 0; k < ch; ++k) {
                double s = 0;
                for (int i = 0; i < ch_x.count[x]; ++i) s += ch_x.w[x][i] * src[(size_t(y) * iw + ch_x.start[x] + i) * ch + k];
                tmp[(size_t(y) * ow + x) * ch + k] = clip8(s);  // Pillow keeps an 8-bit (clipped) intermediate
            }
    std::vector<uint8_t> out(size_t(ow) * oh * ch);
    for (int y = 0; y < oh; ++y)
        for (int x = 0; x < ow; ++x)
            for (int k = 0; k < ch; ++k) {
                double s = 0;
                for (int i = 0; i < ch_y.count[y]; ++i) s += ch_y.w[y][i] * tmp[(size_t(ch_y.start[y] + i) * ow + x) * ch + k];
                out[(size_t(y) * ow + x) * ch + k] = clip8(s);
            }
    return out;
}
}  // namespace

Rgb resize_lanczos(const Rgb& in, int nw, int nh) {
    Rgb o;
    o.w = nw;
    o.h = nh;
    o.px = (in.w == nw && in.h == nh) ? in.px : resize_generic(in.px, in.w, in.h, 3, nw, nh);
    return o;
}

Rgb resize_lanczos_rgba_on_black(const Rgba& in, int nw, int nh) {
    // premultiply, resize, and the result is already "composited on black"
    Rgb pm = flatten_on_black(in);
    return resize_lanczos(pm, nw, nh);
}

Rgb resize_crop(const Rgb& in, int tw, int th) {
    double ia = double(in.w) / in.h, ta = double(tw) / th;
    int nw, nh;
    if (ia > ta) { nh = th; nw = int(th * ia); }
    else { nw = tw; nh = int(tw / ia); }
    nw = std::max(nw, 1);
    nh = std::max(nh, 1);
    Rgb r = resize_lanczos(in, nw, nh);
    int left = (nw - tw) / 2, top = (nh - th) / 2;
    Rgb o;
    o.w = tw;
    o.h = th;
    o.px.assign(size_t(tw) * th * 3, 0);
    for (int y = 0; y < th; ++y)
        for (int x = 0; x < tw; ++x) {
            int sx = x + left, sy = y + top;
            if (sx >= 0 && sx < nw && sy >= 0 && sy < nh)
                std::memcpy(&o.px[(size_t(y) * tw + x) * 3], &r.px[(size_t(sy) * nw + sx) * 3], 3);
        }
    return o;
}

Rgb resize_fit(const Rgb& in, int tw, int th) {
    double ia = double(in.w) / in.h, ta = double(tw) / th;
    int nw, nh;
    if (ia > ta) { nw = tw; nh = int(tw / ia); }
    else { nh = th; nw = int(th * ia); }
    nw = std::max(nw, 1);
    nh = std::max(nh, 1);
    Rgb r = resize_lanczos(in, nw, nh);
    Rgb o;
    o.w = tw;
    o.h = th;
    o.px.assign(size_t(tw) * th * 3, 0);
    int px = (tw - nw) / 2, py = (th - nh) / 2;
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x) {
            int dx = x + px, dy = y + py;
            if (dx >= 0 && dx < tw && dy >= 0 && dy < th)
                std::memcpy(&o.px[(size_t(dy) * tw + dx) * 3], &r.px[(size_t(y) * nw + x) * 3], 3);
        }
    return o;
}

// ------------------------------------------------------------ encoders

namespace {
void to_vec(void* ctx, void* data, int size) {
    auto* v = static_cast<Bytes*>(ctx);
    auto* p = static_cast<uint8_t*>(data);
    v->insert(v->end(), p, p + size);
}
}  // namespace

Bytes encode_png(const Rgb& img) {
    Bytes out;
    if (!stbi_write_png_to_func(to_vec, &out, img.w, img.h, 3, img.px.data(), img.w * 3))
        throw std::runtime_error("PNG encoding failed");
    return out;
}

Bytes encode_jpeg_no_jfif(const Rgb& img, int quality) {
    Bytes j;
    if (!stbi_write_jpg_to_func(to_vec, &j, img.w, img.h, 3, img.px.data(), quality))
        throw std::runtime_error("JPEG encoding failed");
    // Official app uses raw JPEG without JFIF metadata: SOI + (everything from first DQT)
    if (j.size() > 4 && j[2] == 0xFF && j[3] == 0xE0) {
        for (size_t i = 2; i + 1 < j.size(); ++i)
            if (j[i] == 0xFF && j[i + 1] == 0xDB) {
                Bytes r{0xFF, 0xD8};
                r.insert(r.end(), j.begin() + i, j.end());
                return r;
            }
    }
    return j;
}

// ---- GIF -----------------------------------------------------------------

namespace {

struct Color { uint8_t r, g, b; };

// Median cut on the pixel list. Returns palette (<=256).
std::vector<Color> median_cut(const Rgb& img, int max_colors) {
    std::map<uint32_t, uint32_t> hist;
    for (size_t i = 0, n = size_t(img.w) * img.h; i < n; ++i)
        hist[(uint32_t(img.px[i * 3]) << 16) | (uint32_t(img.px[i * 3 + 1]) << 8) | img.px[i * 3 + 2]]++;
    std::vector<std::pair<uint32_t, uint32_t>> cols(hist.begin(), hist.end());
    if (int(cols.size()) <= max_colors) {
        std::vector<Color> p;
        for (auto& c : cols) p.push_back({uint8_t(c.first >> 16), uint8_t(c.first >> 8), uint8_t(c.first)});
        return p;
    }
    struct Box { size_t lo, hi; };  // [lo,hi) in cols
    std::vector<Box> boxes{{0, cols.size()}};
    auto chan = [](uint32_t c, int k) { return int((c >> (16 - 8 * k)) & 0xFF); };
    while (int(boxes.size()) < max_colors) {
        // pick the box with the widest channel range (and >1 colour)
        int bi = -1, bk = 0, brange = 0;
        for (int i = 0; i < int(boxes.size()); ++i) {
            if (boxes[i].hi - boxes[i].lo < 2) continue;
            for (int k = 0; k < 3; ++k) {
                int mn = 255, mx = 0;
                for (size_t j = boxes[i].lo; j < boxes[i].hi; ++j) { mn = std::min(mn, chan(cols[j].first, k)); mx = std::max(mx, chan(cols[j].first, k)); }
                if (mx - mn > brange) { brange = mx - mn; bi = i; bk = k; }
            }
        }
        if (bi < 0) break;
        Box b = boxes[bi];
        std::sort(cols.begin() + b.lo, cols.begin() + b.hi,
                  [&](auto& x, auto& y) { return chan(x.first, bk) < chan(y.first, bk); });
        uint64_t total = 0;
        for (size_t j = b.lo; j < b.hi; ++j) total += cols[j].second;
        uint64_t acc = 0;
        size_t mid = b.lo;
        for (size_t j = b.lo; j < b.hi - 1; ++j) {
            acc += cols[j].second;
            mid = j + 1;
            if (acc * 2 >= total) break;
        }
        boxes[bi] = {b.lo, mid};
        boxes.push_back({mid, b.hi});
    }
    std::vector<Color> pal;
    for (auto& b : boxes) {
        uint64_t r = 0, g = 0, bl = 0, n = 0;
        for (size_t j = b.lo; j < b.hi; ++j) {
            uint32_t c = cols[j].first, w = cols[j].second;
            r += uint64_t(chan(c, 0)) * w; g += uint64_t(chan(c, 1)) * w; bl += uint64_t(chan(c, 2)) * w; n += w;
        }
        pal.push_back({uint8_t((r + n / 2) / n), uint8_t((g + n / 2) / n), uint8_t((bl + n / 2) / n)});
    }
    return pal;
}

void lzw_encode(const std::vector<uint8_t>& idx, int min_code, Bytes& out) {
    const int clear = 1 << min_code, eoi = clear + 1;
    std::map<std::pair<int, uint8_t>, int> dict;
    int next = eoi + 1, bits = min_code + 1;
    Bytes data;
    uint32_t acc = 0;
    int nacc = 0;
    auto emit = [&](int code) {
        acc |= uint32_t(code) << nacc;
        nacc += bits;
        while (nacc >= 8) { data.push_back(acc & 0xFF); acc >>= 8; nacc -= 8; }
    };
    emit(clear);
    int cur = idx[0];
    for (size_t i = 1; i < idx.size(); ++i) {
        uint8_t k = idx[i];
        auto it = dict.find({cur, k});
        if (it != dict.end()) { cur = it->second; continue; }
        emit(cur);
        if (next < 4096) {
            dict[{cur, k}] = next++;
            if (next - 1 == (1 << bits) && bits < 12) ++bits;  // code width grows after the entry that fills it
        } else {
            emit(clear);
            dict.clear();
            next = eoi + 1;
            bits = min_code + 1;
        }
        cur = k;
    }
    emit(cur);
    emit(eoi);
    if (nacc > 0) data.push_back(acc & 0xFF);
    out.push_back(uint8_t(min_code));
    for (size_t p = 0; p < data.size(); p += 255) {
        size_t n = std::min<size_t>(255, data.size() - p);
        out.push_back(uint8_t(n));
        out.insert(out.end(), data.begin() + p, data.begin() + p + n);
    }
    out.push_back(0);
}

}  // namespace

Bytes encode_gif(const std::vector<Rgb>& frames, const std::vector<int>& delays_ms) {
    if (frames.empty()) throw std::runtime_error("GIF needs at least one frame");
    Bytes o;
    const char* hdr = "GIF89a";
    o.insert(o.end(), hdr, hdr + 6);
    int W = frames[0].w, H = frames[0].h;
    put_le16(o, W);
    put_le16(o, H);
    o.push_back(0x70);  // no global colour table, 8 bits colour resolution
    o.push_back(0);
    o.push_back(0);
    if (frames.size() > 1) {  // NETSCAPE2.0 loop forever
        const uint8_t app[] = {0x21, 0xFF, 0x0B, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0', 3, 1, 0, 0, 0};
        o.insert(o.end(), app, app + sizeof(app));
    }
    for (size_t f = 0; f < frames.size(); ++f) {
        const Rgb& im = frames[f];
        std::vector<Color> pal = median_cut(im, 256);
        int bits = 1;
        while ((1 << bits) < int(pal.size())) ++bits;
        pal.resize(size_t(1) << bits, Color{0, 0, 0});
        // map pixels to nearest palette entry (exact matches cached)
        std::vector<uint8_t> idx(size_t(im.w) * im.h);
        std::map<uint32_t, uint8_t> cache;
        for (size_t i = 0; i < idx.size(); ++i) {
            uint32_t key = (uint32_t(im.px[i * 3]) << 16) | (uint32_t(im.px[i * 3 + 1]) << 8) | im.px[i * 3 + 2];
            auto it = cache.find(key);
            if (it == cache.end()) {
                int best = 0;
                long bd = 1L << 60;
                for (size_t p = 0; p < pal.size(); ++p) {
                    long dr = long(im.px[i * 3]) - pal[p].r, dg = long(im.px[i * 3 + 1]) - pal[p].g, db = long(im.px[i * 3 + 2]) - pal[p].b;
                    long d = dr * dr + dg * dg + db * db;
                    if (d < bd) { bd = d; best = int(p); }
                }
                it = cache.emplace(key, uint8_t(best)).first;
            }
            idx[i] = it->second;
        }
        // Graphic Control Extension: disposal 2 (restore to background), no transparency
        int cs = std::max(0, int(std::lround(delays_ms[f] / 10.0)));
        o.insert(o.end(), {0x21, 0xF9, 0x04, 0x08});
        put_le16(o, cs);
        o.push_back(0);
        o.push_back(0);
        o.push_back(0x2C);
        put_le16(o, 0);
        put_le16(o, 0);
        put_le16(o, im.w);
        put_le16(o, im.h);
        o.push_back(uint8_t(0x80 | (bits - 1)));  // local colour table
        for (auto& c : pal) { o.push_back(c.r); o.push_back(c.g); o.push_back(c.b); }
        lzw_encode(idx, std::max(2, bits), o);
    }
    o.push_back(0x3B);
    return o;
}

}  // namespace pixelcolor::imgutil
