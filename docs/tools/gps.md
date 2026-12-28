[Home](../../README.md) · [Documentation](../README.md)

# gps - position and UTC time

Reads a u-blox NEO-6M GPS module and shows the fix: position, altitude, speed, satellites in view and
used, and UTC time. It also keeps the [exclusion zones](#exclusion-zones) that the tools recording a
position respect. Needs the GPS module on a UART. Source: [`src/tools/gps/`](../../src/tools/gps/)
(the zones in `zones.cpp`, their panel in [`src/ui/zones_panel.cpp`](../../src/ui/zones_panel.cpp));
the NMEA parsing is in [`lib/MantisCore/src/mantis_nmea`](../../lib/MantisCore/src/), with host tests
([`test/test_nmea`](../../test/test_nmea/)), and the zone geometry in
[`mantis_geo`](../../lib/MantisCore/src/), with host tests ([`test/test_geo`](../../test/test_geo/)).

## How it works

The module streams NMEA sentences over its UART at 9600 baud; Mantis reads them continuously and keeps
the latest fix. It parses GGA (fix quality, altitude, satellites used), RMC (position, speed, course,
date) and GSV (satellites in view and their signal, C/N0). The module's TX goes to the S3's RX
(GPIO 18) for the data; the module's RX goes to the S3's TX (GPIO 8) so the S3 can send it power-save
commands (see [Power save](#power-save)).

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
| `gps sleep` | Puts the module into backup mode (lowest power) |
| `gps wake` | Brings it back; it reacquires over the next seconds |
| `gps raw` | Dumps the incoming bytes (NMEA, UBX or noise), to check the wiring and the speed |
| `gps baud <n>` | Re-opens the UART at that speed |
| `gps zone` | Lists the exclusion zones, with the distance from you when there is a fix |
| `gps zone here [m] [name]` | Adds a zone centred on the current fix (default 100 m, 10-5000 m), with a name |
| `gps zone name <n> <name>` | Names zone n (`""` takes the name away) |
| `gps zone del <n>` | Deletes zone n |
| `gps zone clear` | Deletes all zones |

`gps zone here` needs a GPS fix, as on the screen; the others do not.

```
mantis> gps
  sentences 118, in view 13 (best SNR 40 dB), used 6, fix q1
  lat 41.890210  lon 12.492231  alt 21 m
  speed 0.0 kn  course 0.0 deg  hdop 1.5
  UTC 2026-12-08 18:30:09
mantis> gps time
  clock set from GPS (UTC; shown in your time zone)
mantis> gps zone here 150 Home
  zone Home added here, 150 m
```

## Screen

**GPS**, in **Modules → GPS**: the status (Searching / Fix), satellites in view with the best signal,
satellites used in the fix, position, altitude, speed, HDOP and UTC time and date. The screen shows UTC
by design; the status bar keeps your local time (the time zone is applied there). Two buttons:

- **Set clock** (with a fix) sets the real-time clock from the GPS;
- **Zones** opens the exclusion zones (below).

## Exclusion zones

A zone is a centre, a radius and a name ("Home", "Office"), kept on the device across restarts (up to
4). Inside any zone the tools that record a position leave it out, for privacy around places like home:
[Wardrive](wardrive.md) logs no access point there, and the [LoRa Logger](lora.md#logger) writes its rows
without a position.

The **Zones** panel says whether you are inside a zone (*Inside: Home*) and lists them by name, each
with its radius and its distance from you (never the coordinates, so a screenshot does not show where
they are). A tap on a zone selects it (a second tap lets it go). Its buttons:

| Button | What it does |
|--------|--------------|
| **Add here** | Asks a name on the on-screen keyboard, then adds a zone of 100 m around the position where the button was tapped (a fix lost while typing does not matter) |
| **Delete** | Deletes the selected zone, or, with none selected, the zone you are in |
| **Rename** | Gives the selected zone (or the one you are in) a new name |
| **Delete all** | Deletes every zone; asks for a second tap within 3 seconds |

A new zone is centred where you are, so **Add here** needs a GPS fix: without one it is off, and a tap
on it says so. Renaming and deleting do not need a fix, so a fix that comes and goes never leaves a zone
stuck. A zone without a name (one set before names existed, or left empty) is shown as *Zone 1*,
*Zone 2*.

The same panel opens from the Wardrive screen (**Zones**) and from the Logger screen (the **Exclusion
zones** row). On the console: `gps zone`. The zones are stored in the `wardrive` NVS namespace, where
the Wardrive tool kept them before they moved here, so zones set earlier are kept (the names in a key
of their own).

## Power save

With the module's RX wired to the S3's TX (GPIO 8), the S3 can command the module. `gps sleep` sends
UBX-RXM-PMREQ to put it into backup mode - the lowest-power state, the radio off - and `gps wake` sends
an edge on the line to bring it back (it then reacquires a fix over the next seconds, quickly if the
backup cell kept the orbit data). The device-wide **Stand By** (the Power screen) sleeps the GPS this
way as part of putting the whole system to sleep. Without the TX pin wired, `gps sleep` is a no-op.

## Notes

**Interference.** The GPS signal is weak, and a clock harmonic close to its frequency disturbs it. On
Mantis the W5500 Ethernet controller on the C5 has a 25 MHz clock whose 63rd harmonic, 1575.000 MHz,
falls 420 kHz from the GPS frequency, so the firmware keeps the W5500 in reset unless a wired tool is in
use (see [Ethernet](ethernet.md#only-while-a-wired-tool-is-in-use)). A fix with only 4 or 5 satellites
is at the margin: covering part of the sky over the antenna (a hand, a body) can make it drop.

The screen appears only when the board profile has the GPS pins. With `log debug` the tool logs a
diagnostic line every five seconds (sentences, in view, best SNR, used, quality). Used for wardriving
([wardrive](wardrive.md)), by the [LoRa Logger](lora.md#logger) and as a time source. See
[responsible use](../responsible-use.md).
