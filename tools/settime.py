"""Sets the clock of Mantis to the time of this PC, through the serial console.

usage:  python tools/settime.py <port> [--zone TZ]

    python tools/settime.py COM9
    python tools/settime.py /dev/ttyACM0 --zone "CET-1CEST,M3.5.0,M10.5.0/3"

The time is sent in UTC; Mantis shows it in its own time zone (console: time zone <TZ>), which
--zone sets as well. With a DS3231 real-time clock the time is kept across restarts.

The port is opened without moving the DTR and RTS lines, so the board is not restarted.
Needs pyserial.

SPDX-License-Identifier: GPL-3.0-only
Copyright (C) 2026 SmartiLab
"""
import argparse
import sys
import time

import serial


def open_port(name):
    port = serial.Serial()
    port.port = name
    port.baudrate = 115200
    port.timeout = 0.2
    port.dtr = False
    port.rts = False
    port.open()
    return port


def command(port, text, wait=1.0):
    port.reset_input_buffer()
    port.write(text.encode() + b"\r")
    deadline = time.time() + wait
    answer = b""
    while time.time() < deadline:
        answer += port.read(4096)
    return answer.decode("utf-8", errors="replace")


def main():
    parser = argparse.ArgumentParser(description="Set the Mantis clock to the time of this PC.")
    parser.add_argument("port", help="serial port of the board, e.g. COM9 or /dev/ttyACM0")
    parser.add_argument("--zone", help="POSIX time zone to set as well")
    args = parser.parse_args()

    try:
        port = open_port(args.port)
    except serial.SerialException as e:
        sys.exit(f"cannot open {args.port}: {e}")
    with port:
        command(port, "", 0.3)
        if args.zone:
            command(port, f'time zone "{args.zone}"')
        # Send at the start of a second, so that the clock is right to within a few milliseconds.
        time.sleep(1 - (time.time() % 1))
        answer = command(port, f"time set @{int(time.time())}", 1.5)
    print(answer.strip())
    if "not set" in answer or "error" in answer:
        sys.exit(1)


if __name__ == "__main__":
    main()
