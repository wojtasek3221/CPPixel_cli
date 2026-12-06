// Reads "HEX_CODEPOINT HEIGHT" lines from stdin; prints "cp width bytes-hex" using the C++ renderer.
#include <iostream>
#include <sstream>

#include "pixelcolor/text.hpp"

using namespace pixelcolor;

int main(int argc, char** argv) {
    std::string font = argc > 1 ? argv[1] : FontConfig{}.resolved_path();
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream is(line);
        std::string cps;
        int h;
        is >> cps >> h;
        char32_t cp = char32_t(std::stoul(cps, nullptr, 16));
        detail::RenderContext ctx{h, font, h, 0, 0, 128};
        Bytes out;
        int w = 0;
        if (detail::char_to_hex(cp, ctx, out, w)) std::cout << cps << " " << w << " " << to_hex(out) << "\n";
        else std::cout << cps << " ERR\n";
    }
}
