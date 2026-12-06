#include "unicode_util.hpp"

#include <algorithm>

namespace pixelcolor {

std::u32string utf8_decode(const std::string& s) {
    std::u32string out;
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = s[i];
        int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (len == 0 || i + len > n) {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        char32_t cp = len == 1 ? c : c & (0xFF >> (len + 1));
        bool ok = true;
        for (int k = 1; k < len; ++k) {
            unsigned char cc = s[i + k];
            if ((cc & 0xC0) != 0x80) { ok = false; break; }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (!ok || (len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) || cp > 0x10FFFF) {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        out.push_back(cp);
        i += len;
    }
    return out;
}

std::string utf8_encode(const std::u32string& s) {
    std::string o;
    for (char32_t c : s) {
        if (c < 0x80) o.push_back(char(c));
        else if (c < 0x800) { o.push_back(char(0xC0 | (c >> 6))); o.push_back(char(0x80 | (c & 0x3F))); }
        else if (c < 0x10000) { o.push_back(char(0xE0 | (c >> 12))); o.push_back(char(0x80 | ((c >> 6) & 0x3F))); o.push_back(char(0x80 | (c & 0x3F))); }
        else { o.push_back(char(0xF0 | (c >> 18))); o.push_back(char(0x80 | ((c >> 12) & 0x3F))); o.push_back(char(0x80 | ((c >> 6) & 0x3F))); o.push_back(char(0x80 | (c & 0x3F))); }
    }
    return o;
}

namespace {
struct Range { char32_t lo, hi; };
const Range kWide[] = {
#include "eaw_table.inc"
};
}  // namespace

bool east_asian_wide(char32_t cp) {
    const Range* e = std::end(kWide);
    const Range* it = std::upper_bound(std::begin(kWide), e, cp, [](char32_t v, const Range& r) { return v < r.lo; });
    if (it == std::begin(kWide)) return false;
    --it;
    return cp >= it->lo && cp <= it->hi;
}

bool is_emoji(char32_t c) {
    return (0x1F600 <= c && c <= 0x1F64F) || (0x1F300 <= c && c <= 0x1F5FF) || (0x1F680 <= c && c <= 0x1F6FF) ||
           (0x1F1E6 <= c && c <= 0x1F1FF) || (0x2600 <= c && c <= 0x26FF) || (0x2700 <= c && c <= 0x27BF) ||
           (0x1F900 <= c && c <= 0x1F9FF) || (0x1FA00 <= c && c <= 0x1FA6F) || (0x1FA70 <= c && c <= 0x1FAFF) ||
           (0x231A <= c && c <= 0x231B) || (0x23E9 <= c && c <= 0x23F3) || (0x25AA <= c && c <= 0x25AB) ||
           (0x25B6 <= c && c <= 0x25C0) || (0x25FB <= c && c <= 0x25FE) || (0x2934 <= c && c <= 0x2935) ||
           c == 0x3030 || c == 0x303D || (0x3297 <= c && c <= 0x3299);
}

}  // namespace pixelcolor
