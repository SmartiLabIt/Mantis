# gps - position and UTC time

Reads a u-blox NEO-6M GPS module and shows the fix: position, altitude, speed, satellites in view and
used, and UTC time. Needs the GPS module on a UART. Source: [`src/tools/gps/`](../../src/tools/gps/);
the NMEA parsing is in [`lib/MantisCore/src/mantis_nmea`](../../lib/MantisCore/src/), with host tests
([`test/test_nmea`](../../test/test_nmea/)).

## How it works

The module streams NMEA sentences over its UART at 9600 baud; Mantis reads them continuously and keeps
the latest fix. It parses GGA (fix quality, altitude, satellites used), RMC (position, speed, course,
date) and GSV (satellites in view and their signal, C/N0). It is read-only: the module's RX line is
not driven, so only its TX need be wired, to a free pin.

A first fix from cold can take a few minutes, even outdoors with a clear sky, while the module
downloads the satellites' orbit data; keep it still with the antenna facing the sky. "Satellites in
view" with a strong signal but no fix means the antenna is fine and the module is still acquiring. The
module's backup cell keeps that data between power-ups, so later fixes are quick - leave it powered
for a while to charge the cell.

## Command `gps`

| Command | What it does |
|---------|--------------|
| `gps` | Shows the fix: satellites in view and used, position, altitude, speed, HDOP, UTC time |
| `gps time` | Sets the clock from the GPS (UTC; shown in your time zone) |

```
mantis> gps
  sentences 118, in view 13 (best SNR 40 dB), used 6, fix q1
  lat 41.961949  lon 12.792165  alt 141 m
  speed 0.0 kn  course 0.0 deg  hdop 1.5
  UTC 2026-12-08 18:30:09
mantis> gps time
  clock set from GPS (UTC; shown in your time zone)
```

## Screen

**GPS**, in **Modules → GPS**: the status (Searching / Fix), satellites in view with the best signal,
satellites used in the fix, position, altitude, speed, HDOP and UTC time and date. With a fix, a **Set
clock from GPS** button sets the real-time clock. The screen shows UTC by design; the status bar keeps
your local time (the time zone is applied there).

## Notes

Receive only. The screen appears only when the board profile has the GPS pins. With `log debug` the
tool logs a diagnostic line every five seconds (sentences, in view, best SNR, used, quality). Used for
wardriving ([wardrive](wardrive.md)) and as a time source. See [responsible use](../responsible-use.md).
