"""Copies a file from the SD card of Mantis to this PC, through the serial console.

usage:  python tools/sdget.py <port> <file on the card> [local file]

    python tools/sdget.py COM9 /mantis/cap-20261206-022401.pcap
    python tools/sdget.py /dev/ttyACM0 /mantis/alerts.csv alerts.csv

The card stays in the device. The file arrives as base64 text and is checked with its CRC-32.
'sd ls /mantis' on the console lists the files. The port is opened without moving the DTR and
RTS lines, so the board is not restarted. Needs pyserial.

SPDX-License-Identifier: GPL-3.0-only
Copyright (C) 2026 SmartiLab
"""
import argparse
import base64
import os
import re
import sys
import time
import zlib

import serial

BASE64_LINE = re.compile(r"^[A-Za-z0-9+/]+={0,2}$")


def open_port(name):
    port = serial.Serial()
    port.port = name
    port.baudrate = 115200
    port.timeout = 0.2
    port.dtr = False
    port.rts = False
    port.open()
    return port


def receive(port, remote, timeout):
    port.reset_input_buffer()
    port.write(f'sd get "{remote}"\r'.encode())
    size = None
    data = bytearray()
    buf = b""
    deadline = time.time() + timeout
    last_report = time.time()
    while time.time() < deadline:
        buf += port.read(65536)
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            line = raw.strip().decode("ascii", errors="ignore")
            if line.startswith("error"):
                sys.exit(f"device: {line}")
            if line.startswith("MANTIS-FILE-END"):
                return size, bytes(data), int(line.split()[1], 16)
            if line.startswith("MANTIS-FILE "):
                size = int(line.split()[1])
                data = bytearray()
                deadline = time.time() + timeout + size / 20000  # at least ~20 KB/s
            elif size is not None and len(line) % 4 == 0 and BASE64_LINE.match(line):
                data += base64.b64decode(line)
                if time.time() - last_report > 1 and size:
                    last_report = time.time()
                    print(f"\r  {len(data) * 100 // size:3d}%  {len(data) // 1024} KB", end="", flush=True)
            # anything else (a log line written meanwhile, the prompt) is not part of the file
    sys.exit("no file received: is the name right? ('sd ls /mantis')")


def main():
    parser = argparse.ArgumentParser(description="Copy a file from the SD card of Mantis.")
    parser.add_argument("port", help="serial port of the board, e.g. COM9 or /dev/ttyACM0")
    parser.add_argument("remote", help="file on the card, e.g. /mantis/cap-20261206-022401.pcap")
    parser.add_argument("local", nargs="?", help="where to save it (default: same name, here)")
    parser.add_argument("--timeout", type=float, default=30.0, help="seconds to wait (default 30)")
    args = parser.parse_args()

    local = args.local or os.path.basename(args.remote)
    try:
        port = open_port(args.port)
    except serial.SerialException as e:
        sys.exit(f"cannot open {args.port}: {e}")
    start = time.time()
    with port:
        for attempt in range(1, 4):  # a log line written in the middle of the data spoils it: retry
            size, data, crc = receive(port, args.remote, args.timeout)
            print("\r", end="")
            if len(data) == size and zlib.crc32(data) & 0xFFFFFFFF == crc:
                break
            print(f"  attempt {attempt}: damaged in transit, trying again")
            time.sleep(0.5)
        else:
            sys.exit("the file did not arrive intact in three attempts")
    with open(local, "wb") as f:
        f.write(data)
    seconds = time.time() - start
    print(f"saved {local}: {size} bytes in {seconds:.1f} s, CRC {crc:08X} ok")


if __name__ == "__main__":
    main()
