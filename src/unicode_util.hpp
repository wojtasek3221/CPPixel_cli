#pragma once
#include <string>

namespace pixelcolor {

// Decodes UTF-8; invalid sequences become U+FFFD. (Python iterates str by code point; so do we.)
std::u32string utf8_decode(const std::string& s);
std::string utf8_encode(const std::u32string& s);

// East Asian Width is W or F (unicodedata.east_asian_width(c) in ('W','F'))
bool east_asian_wide(char32_t cp);

// lib/emoji_manager.py::is_emoji (same code point ranges)
bool is_emoji(char32_t cp);

}  // namespace pixelcolor
