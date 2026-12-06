# CPPixel_cli
pypixelcolor library ported over to c++

## structure comparison
| Python | C++ |
|---|---|
| `lib/transport/send_plan.py`, crc32 | `types.hpp`, `core.cpp` |
| `lib/device_info.py` | `device_info.hpp`, `core.cpp` |
| `commands/*.py` (18 commands) | `commands.hpp/.cpp` (typed API + string dispatcher) |
| `commands/send_text/*` (Pillow text) | `text.cpp`, `font.cpp` (FreeType + HarfBuzz) |
| `commands/send_image.py` (Pillow) | `image.cpp`, `imgutil.cpp` (stb_image, Pillow-style Lanczos, PNG/GIF encoders) |
| `lib/device_session.py`, `ack_manager.py` | `session.hpp/.cpp` |
| bleak scanning/connection |  `IBleTransport` |
| `cli.py` | `tools/pixelcolor_cli.cpp` (offline `--dump` mode) |

## advantages over python
* noticeably lighter and a bit faster
* ability to compile an native binary

## Known differences from Python

* **Images**: PNG, GIF, JPEG, BMP only (no WebP/TIFF/HEIC). GIFs are re-encoded with a median-cut palette,
  infinite loop, disposal 2. Output files are not byte-identical to Pillow's (same pixels).
* **Emoji**: JPEG bytes differ from Pillow's (decodes the same, no JFIF header, as the device requires).
  Downloading Twemoji is up to the host (`set_emoji_provider`).
* **Text shaping**: uses HarfBuzz per script run, without FriBidi, so *mixed* LTR/RTL strings in
  `var_width` mode are not bidi-reordered. Without HarfBuzz a plain FreeType layout is used (only exotic
  combining marks / zero-width characters differ).
* `set_clock_mode` date: Python rejects 4-digit years (a bug); the port accepts `DD/MM/YYYY` and `DD/MM/YY`.
* Python's `send_text` raises when more than 255 blocks are produced; the port throws `std::invalid_argument` too.
* Positional order of `send_image` is `path, resize_method, save_slot` (Python's CLI mis-maps the injected `device_info`).

## Debugging
You can dump the exact command output using the `--dump` flag but this may not be very useful against real hardware
`pixelcolor_cli --size 32x32 --dump -c send_text "Hi" color=ff0000`

## Future plans
Implement compatibility with windows Bluetooth stack




