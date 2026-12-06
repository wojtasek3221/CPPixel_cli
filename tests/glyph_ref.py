"""Exhaustive glyph parity: python char_to_hex vs the C++ renderer, for all codepoints the font maps."""
import sys, subprocess
sys.path.insert(0, sys.argv[1])
from fontTools.ttLib import TTFont
from pypixelcolor.commands.send_text.image_processing import char_to_hex
from pypixelcolor.commands.send_text.models import RenderContext
from pypixelcolor.commands.send_text.encoding import _logic_reverse_bits_order_bytes, encode_character_block
from pypixelcolor.lib.font_config import UNIFONT_PATH
from pypixelcolor.lib.emoji_manager import is_emoji

cmap = TTFont(UNIFONT_PATH, lazy=True).getBestCmap()
cps = sorted(c for c in cmap if not is_emoji(chr(c)) and c != 0)
heights = [int(h) for h in sys.argv[3].split(",")]
inp = "".join(f"{c:x} {h}\n" for h in heights for c in cps)
out = subprocess.run([sys.argv[2], UNIFONT_PATH], input=inp, capture_output=True, text=True).stdout.splitlines()
bad = 0; i = 0
for h in heights:
    ctx = RenderContext(char_height=h, font_path=UNIFONT_PATH, font_size=h, font_offset=(0, 0), pixel_threshold=128)
    for c in cps:
        data, w = char_to_hex(chr(c), ctx)
        py = f"{c:x} {w} {_logic_reverse_bits_order_bytes(data).hex()}" if data else f"{c:x} ERR"
        if out[i] != py:
            bad += 1
            if bad <= 8: print("MISMATCH h=%d U+%04X\n py :%s\n cpp:%s" % (h, c, py[:140], out[i][:140]))
        i += 1
print(f"glyphs compared: {i}, mismatches: {bad}")
