"""Checks that the Mantis interface stays alive and navigable - in particular that a blocking job
(a Wi-Fi join and scan, a BLE connect, an Ethernet bring-up) does NOT freeze the touch screen.

usage:  python tools/navcheck.py <port> [--busy-screen NAME] [--busy-tap X Y]

    python tools/navcheck.py COM9

What it does, over the USB console (it never resets the board):

  1. Liveness: reboots, waits, and reads the framebuffer. The main loop must advance the splash to
     the menu on its own, so a non-blank screen here means the loop runs.
  2. Render sweep: opens each tool screen by name and confirms it draws something (non-blank), and
     that navigating between screens changes the display.
  3. No-freeze: opens a screen with a blocking action (the Network screen by default), taps its
     action button, and reads the framebuffer twice about 1.2 s apart. While the job runs the screen
     shows a spinner, so the two frames MUST differ: if they are identical the main loop is blocked
     and the touch would be frozen - the exact bug this guards against.

Injected taps go through the same handler as a real tap, so this checks the loop and the tap
handling. It cannot press the physical touch digitiser for you - that needs a finger - but the
freezes seen in the field were the loop stalling in a blocking job, which step 3 catches.

Exit code 0 if every check passes, 1 otherwise.

Needs pyserial. SPDX-License-Identifier: GPL-3.0-only. Copyright (C) 2026 SmartiLab
"""
import argparse
import base64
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


def send(port, text, wait=0.8):
    port.reset_input_buffer()
    port.write(text.encode() + b"\r")
    time.sleep(wait)
    return port.read(port.in_waiting or 1).decode("ascii", errors="ignore")


def read_frame(port, timeout=20.0):
    """Returns the framebuffer as raw bytes (all rows joined), or None on failure."""
    port.reset_input_buffer()
    port.write(b"screenshot\r")
    deadline = time.time() + timeout
    width = row_chars = None
    rows = []
    buf = b""
    while time.time() < deadline:
        buf += port.read(4096)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            line = line.strip().decode("ascii", errors="ignore")
            if line.startswith("MANTIS-SCREENSHOT-END"):
                return b"".join(rows)
            if line.startswith("MANTIS-SCREENSHOT "):
                parts = line.split()
                width = int(parts[1])
                row_chars = (2 * width + 2) // 3 * 4
                rows = []
            elif width and len(line) == row_chars:
                rows.append(base64.b64decode(line))
    return None


def blankness(frame):
    """Fraction of the frame equal to its most common byte pair - ~1.0 means a blank screen."""
    if not frame:
        return 1.0
    from collections import Counter
    pairs = Counter(frame[i : i + 2] for i in range(0, len(frame) - 1, 2))
    top = pairs.most_common(1)[0][1]
    return top / max(1, len(frame) // 2)


PASS, FAIL = "PASS", "FAIL"
results = []


def check(name, ok, detail=""):
    results.append(ok)
    tag = PASS if ok else FAIL
    # Show the detail only when it adds something: always on failure, never a stale label on pass.
    print(f"  [{tag}] {name}" + (f" - {detail}" if detail and not ok else ""))
    return ok


# The tool screens to sweep (by the start of their title, as `screen` matches them).
SWEEP = ["wifi", "channels", "signal", "probes", "stations", "ble", "gatt", "tracker",
         "system", "sd", "network"]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("port")
    ap.add_argument("--busy-screen", default="network", help="screen with a blocking action")
    # The action button sits just above the joystick legend at the foot of the screen (y 300-320).
    ap.add_argument("--busy-tap", nargs=2, type=int, default=[120, 272], metavar=("X", "Y"),
                    help="coordinates of the action button on that screen")
    args = ap.parse_args()

    port = open_port(args.port)
    try:
        print("Rebooting the device...")
        # The S3 takes its USB off the bus as it restarts (hal::restart): the port goes away and comes
        # back, so it is closed here and opened again once the board is up.
        port.write(b"reboot\r")
        time.sleep(0.5)
        port.close()
        time.sleep(4.0)  # boot + splash
        for _ in range(20):
            try:
                port = open_port(args.port)
                break
            except serial.SerialException:
                time.sleep(1.0)
        send(port, "", wait=0.5)  # wake the console

        # 1. Liveness: the main loop must have drawn the menu on its own.
        frame = read_frame(port)
        check("liveness after reboot (menu rendered)", frame is not None and blankness(frame) < 0.97,
              "blank screen" if frame else "no framebuffer")

        # 2. Render sweep: every screen draws, and navigation changes the display.
        prev = None
        changed = 0
        drawn = 0
        for name in SWEEP:
            out = send(port, f"screen {name}", wait=0.6)
            if "no screen" in out:
                continue
            f = read_frame(port)
            if f is None:
                continue
            drawn += 1
            if blankness(f) > 0.985:
                check(f"screen '{name}' renders", False, "blank")
            if prev is not None and f != prev:
                changed += 1
            prev = f
        check("screens render and navigation changes the display",
              drawn >= 5 and changed >= drawn // 2, f"{drawn} drawn, {changed} changed")

        # 3. No-freeze: a blocking action must not stall the loop (the spinner animates). The Network
        # screen starts its job only when a Wi-Fi network is saved, so if none is set we save a
        # throwaway one (a join to a non-existent SSID is a real blocking job) and forget it after; a
        # real saved network is left untouched.
        dummy = "no saved network" in send(port, "netscan", wait=0.8)
        if dummy:
            # 'set' saves the creds without joining; 'net' would join synchronously here and block the
            # loop (freezing the console), so the real blocking job stays the screen's worker task.
            send(port, "netscan set MantisNavcheck navcheckpass", wait=0.8)
        try:
            send(port, f"screen {args.busy_screen}", wait=0.8)
            before = read_frame(port)
            x, y = args.busy_tap
            send(port, f"tap {x} {y}", wait=0.2)  # start the job
            # Sample several frames across the job: an animating spinner makes consecutive frames differ.
            frames = [read_frame(port)]
            for _ in range(4):
                time.sleep(0.35)
                frames.append(read_frame(port))
            started = frames[0] is not None and frames[0] != before
            animated = any(f is not None and g is not None and f != g
                           for f, g in zip(frames, frames[1:]))
            if not started:
                check("blocking action starts a job (spinner shown)", False,
                      "frame did not change after the tap - no job started")
            else:
                check("UI stays live during a blocking job (spinner animates)", animated,
                      "frames identical during the job - the loop is FROZEN")
            time.sleep(8.0)  # let the job finish before leaving the device idle
            send(port, "", wait=0.5)
        finally:
            if dummy:
                send(port, "netscan leave", wait=1.0)
                send(port, "netscan forget", wait=1.0)
    finally:
        port.close()

    ok = all(results)
    print(f"\n{'ALL CHECKS PASSED' if ok else 'SOME CHECKS FAILED'} ({sum(results)}/{len(results)})")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
