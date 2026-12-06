"""Saves what the Mantis display shows as a PNG image, through the serial console.

usage:  python tools/screenshot.py <port> <file.png> [--command TEXT] [--tap X Y ...] [--scale N]

    python tools/screenshot.py COM9 menu.png
    python tools/screenshot.py /dev/ttyACM0 sysinfo.png --tap 120 60 --scale 2
    python tools/screenshot.py COM9 splash.png --command splash

--command   runs a console command before the screenshot (can be repeated).
--tap X Y   taps the screen at X,Y before the screenshot (can be repeated); 0,0 = top left.
--scale N   enlarges the image N times, without smoothing (default 1).

The port is opened without moving the DTR and RTS lines, so the board is not restarted.
Needs pyserial and Pillow.

SPDX-License-Identifier: GPL-3.0-only
Copyright (C) 2026 SmartiLab
"""
import argparse
import base64
import sys
import time

import serial
from PIL import Image


def open_port(name):
    port = serial.Serial()
    port.port = name
    port.baudrate = 115200
    port.timeout = 0.2
    port.dtr = False
    port.rts = False
    port.open()
    return port


def command(port, text, wait=0.6):
    port.reset_input_buffer()
    port.write(text.encode() + b"\r")
    time.sleep(wait)
    return port.read(port.in_waiting or 1)


def read_screenshot(port, timeout=20.0):
    port.reset_input_buffer()
    port.write(b"screenshot\r")
    deadline = time.time() + timeout
    width = height = None
    rows = []
    buf = b""
    while time.time() < deadline:
        buf += port.read(4096)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            line = line.strip().decode("ascii", errors="ignore")
            if line.startswith("MANTIS-SCREENSHOT-END"):
                return width, height, rows
            if line.startswith("MANTIS-SCREENSHOT "):
                parts = line.split()
                width, height = int(parts[1]), int(parts[2])
                row_chars = (2 * width + 2) // 3 * 4  # base64 length of one row of RGB565 pixels
                rows = []
            elif line.startswith("error"):
                sys.exit(f"device: {line}")
            elif width and len(line) == row_chars:
                rows.append(base64.b64decode(line))
            # anything else (a log line written meanwhile, the prompt) is not part of the image
    sys.exit("no screenshot received: is the firmware running, with a display?")


def to_image(width, height, rows):
    img = Image.new("RGB", (width, height))
    px = img.load()
    for y, row in enumerate(rows[:height]):
        for x in range(min(width, len(row) // 2)):
            c = (row[2 * x] << 8) | row[2 * x + 1]
            r, g, b = (c >> 11) & 0x1F, (c >> 5) & 0x3F, c & 0x1F
            px[x, y] = ((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))
    return img


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("port")
    ap.add_argument("file")
    ap.add_argument("--command", action="append", default=[])
    ap.add_argument("--tap", nargs=2, type=int, action="append", metavar=("X", "Y"), default=[])
    ap.add_argument("--scale", type=int, default=1)
    args = ap.parse_args()

    port = open_port(args.port)
    try:
        command(port, "")  # wake the console
        for text in args.command:
            command(port, text, wait=0.8)
        for x, y in args.tap:
            command(port, f"tap {x} {y}", wait=0.8)
        width, height, rows = read_screenshot(port)
    finally:
        port.close()
    img = to_image(width, height, rows)
    if args.scale > 1:
        img = img.resize((width * args.scale, height * args.scale), Image.NEAREST)
    img.save(args.file)
    print(f"saved {args.file} ({width}x{height})")


if __name__ == "__main__":
    main()
