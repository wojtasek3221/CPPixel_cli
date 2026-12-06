"""Runs the same cases through pypixelcolor and prints windows as hex (for diffing with pixelcolor_cli)."""
import sys, os
sys.path.insert(0, sys.argv[1])  # path to pypixelcolor src
from pypixelcolor.commands import COMMANDS
from pypixelcolor.lib.args import build_command_args
from pypixelcolor.lib.device_info import DeviceInfo, LED_SIZE_MAP

def devinfo(w, h):
    led = next((k for k, v in LED_SIZE_MAP.items() if v == (w, h)), 0)
    return DeviceInfo(device_type=0, mcu_version="unknown", wifi_version="unknown", width=w, height=h,
                      has_wifi=False, password_flag=255, led_type=led)

for line in open(sys.argv[2], encoding="utf-8"):
    line = line.rstrip("\n")
    if not line or line.startswith("#"):
        continue
    parts = line.split("|")
    size, cmd, params = parts[0], parts[1], parts[2:]
    w, h = map(int, size.split("x"))
    pos, kw = build_command_args(params)
    try:
        plan = COMMANDS[cmd](*pos, **kw, **({"device_info": devinfo(w, h)} if cmd in ("send_text", "send_image", "set_pixel") else {}))
        print(f"## {line}")
        for win in plan.windows:
            print(win.data.hex())
    except Exception as e:
        print(f"## {line}")
        print("ERR", type(e).__name__)
