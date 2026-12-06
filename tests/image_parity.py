"""Image path check: run pypixelcolor and the C++ port on the same inputs, decode the PNG/GIF each
one would put on the wire, and compare headers (exact) and pixels (tolerance: different resamplers/encoders)."""
import io, subprocess, sys, zlib, struct, tempfile, os
sys.path.insert(0, sys.argv[1]); CLI = sys.argv[2]
import logging; logging.disable(logging.CRITICAL)
from PIL import Image, ImageDraw
import numpy as np
from pypixelcolor.commands.send_image import send_image
from pypixelcolor.lib.device_info import DeviceInfo, LED_SIZE_MAP

def devinfo(w, h):
    led = next((k for k, v in LED_SIZE_MAP.items() if v == (w, h)), 0)
    return DeviceInfo(0, "u", "u", w, h, False, 255, led)

def unpack(windows_hex):
    """-> (is_gif, size, crc, slot, payload, n_windows, options) and verifies framing."""
    payload = b""; opts = []
    for i, wh in enumerate(windows_hex):
        m = bytes.fromhex(wh)
        assert struct.unpack("<H", m[:2])[0] == len(m), "length prefix"
        f = m[2:]; kind, z, opt = f[0], f[1], f[2]
        size, crc = struct.unpack("<II", f[3:11]); tail = f[11:13]
        assert z == 0 and opt == (0 if i == 0 else 2)
        payload += f[13:]; opts.append(opt)
    assert len(payload) == size and (zlib.crc32(payload) & 0xFFFFFFFF) == crc, "size/crc"
    return kind == 3, size, tail[1], payload, len(windows_hex)

def cpp(path, w, h, extra=()):
    out = subprocess.run([CLI, "--size", f"{w}x{h}", "--dump", "-c", "send_image", path, *extra], capture_output=True, text=True)
    assert out.returncode == 0, out.stderr
    return [l for l in out.stdout.splitlines() if not l.startswith("#")]

def py(path, w, h, **kw):
    plan = send_image(path, device_info=devinfo(w, h), **kw)
    return [win.data.hex() for win in plan.windows]

tmp = tempfile.mkdtemp()
def make_png(name, size, mode="RGB", alpha=False):
    im = Image.new("RGBA" if alpha else "RGB", size, (0, 0, 0, 0) if alpha else (10, 20, 30))
    d = ImageDraw.Draw(im)
    for i in range(0, size[0], 7): d.line([(i, 0), (size[0] - i, size[1])], fill=(255, 40 + i % 200, 90, 255 if not alpha else 200), width=2)
    d.ellipse([size[0] // 4, size[1] // 4, size[0] * 3 // 4, size[1] * 3 // 4], outline=(0, 255, 0, 255), width=2)
    if mode == "P": im = im.convert("P", palette=Image.Palette.ADAPTIVE)
    p = os.path.join(tmp, name); im.save(p); return p

def make_gif(name, size, frames=5):
    ims = []
    for i in range(frames):
        im = Image.new("RGB", size, (0, 0, 0)); d = ImageDraw.Draw(im)
        d.rectangle([i * 3, i * 2, i * 3 + size[0] // 3, i * 2 + size[1] // 3], fill=(255, 40 * i, 255 - 40 * i))
        d.text((2, 2), str(i), fill=(255, 255, 255)); ims.append(im)
    p = os.path.join(tmp, name)
    ims[0].save(p, save_all=True, append_images=ims[1:], duration=[80, 120, 100, 100, 250][:frames], loop=0); return p

def decode(payload, gif):
    im = Image.open(io.BytesIO(payload))
    if not gif: return [np.asarray(im.convert("RGB")).astype(int)], [0]
    fr, du = [], []
    from PIL import ImageSequence
    for f in ImageSequence.Iterator(im): fr.append(np.asarray(f.convert("RGB")).astype(int)); du.append(f.info.get("duration"))
    return fr, du

cases = [
    ("rgb_exact.png", make_png("a.png", (32, 32)), 32, 32, {}, ()),
    ("rgb_big_crop.png", make_png("b.png", (200, 120)), 64, 32, {}, ()),
    ("rgb_big_fit.png", make_png("c.png", (200, 120)), 64, 32, {"resize_method": "fit"}, ("resize_method=fit",)),
    ("rgba_alpha.png", make_png("d.png", (100, 100), alpha=True), 32, 32, {}, ()),
    ("palette.png", make_png("e.png", (64, 64), mode="P"), 64, 64, {}, ()),
    ("upscale.png", make_png("f.png", (16, 16)), 64, 64, {}, ()),
    ("tall_fit.png", make_png("g.png", (40, 160)), 96, 16, {"resize_method": "fit"}, ("resize_method=fit",)),
    ("slot.png", make_png("h.png", (64, 64)), 64, 64, {"save_slot": 3}, ("save_slot=3",)),
    ("anim.gif", make_gif("i.gif", (48, 48)), 32, 32, {}, ()),
    ("anim_exact.gif", make_gif("j.gif", (64, 32), 4), 64, 32, {}, ()),
    ("anim_big.gif", make_gif("k.gif", (300, 200), 3), 64, 64, {}, ()),
]
bad = 0
for name, path, w, h, kw, extra in cases:
    a, b = py(path, w, h, **kw), cpp(path, w, h, extra)
    ga, sa, sla, pa, na = unpack(a); gb, sb, slb, pb, nb = unpack(b)
    fa, da = decode(pa, ga); fb, db = decode(pb, gb)
    okmeta = (ga == gb and sla == slb and len(fa) == len(fb) and fa[0].shape == fb[0].shape == (h, w, 3))
    diff = max(int(np.abs(x - y).max()) for x, y in zip(fa, fb)) if okmeta else -1
    mean = max(float(np.abs(x - y).mean()) for x, y in zip(fa, fb)) if okmeta else -1
    okdur = da == db
    status = "OK " if okmeta and okdur and mean < 3 else "BAD"
    if status == "BAD": bad += 1
    print(f"{status} {name:18s} gif={gb!s:5} frames={len(fb)} windows py/cpp={na}/{nb} bytes py/cpp={sa}/{sb} maxdiff={diff} meandiff={mean:.2f} durations_equal={okdur}")
print("image checks failed:", bad)
