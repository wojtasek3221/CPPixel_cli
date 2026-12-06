// Minimal FreeType text rasteriser that reproduces what the Python code obtains from
// PIL.ImageDraw.text(..., anchor="la") on an 'L' image.
#pragma once

#include <memory>
#include <string>

#include "pixelcolor/text.hpp"

namespace pixelcolor::detail {

class Font {
public:
    // Cached per (path, size). Throws std::runtime_error if the font cannot be opened.
    static std::shared_ptr<Font> get(const std::string& path, int size);
    ~Font();

    // Draws `text` with its top-left (ascender line) at (ox, oy) on a black w*h canvas.
    GrayImage draw(const std::u32string& text, int w, int h, int ox, int oy) const;

    // PIL's textbbox width (bbox[2]-bbox[0]) for horizontal text starting at the origin.
    int bbox_width(const std::u32string& text) const;

    struct Impl;  // (public so layout helpers in font.cpp can name it)

private:
    Font() = default;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pixelcolor::detail
