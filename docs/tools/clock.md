[Home](../../README.md) · [Documentation](../README.md)

# clock - Date, time and time zone

Keeps the date and time, shown in the status bar and written in the files the tools save. Runs on
every board; with a [DS3231 real-time clock](../hardware/rtc-ds3231.md) the time survives
restarts and power cuts. Source: [`src/core/clock.cpp`](../../src/core/clock.cpp),
[`src/tools/clock/clock.cpp`](../../src/tools/clock/clock.cpp),
[`src/ui/screens/clock_screen.cpp`](../../src/ui/screens/clock_screen.cpp).

<p align="center"><img src="../images/ui-clock.png" alt="Clock screen" width="200"></p>

## Where the time comes from

- **At start**, from the real-time clock, if the board has one and it holds a valid time.
- **By hand**: on the **Clock** screen, or with `time set` in the console. Both also set the
  real-time clock.
- **From the PC**: `tools/settime.py` sends the time of the PC through the console.
- Without a real-time clock, a time set by hand is lost at every restart.

Mantis keeps the time in UTC and shows it in the time zone you choose: the clock itself never
needs changing for summer time.

## Screen

**Clock** in the menu shows the time, the date, the time zone, where the time comes from and the
temperature of the DS3231.

- **Set date and time**: year, month, day, hour and minute, each with **-** and **+** (they wrap
  around, like a watch: after 59 minutes comes 00). **Save** sets the clock with the seconds at
  00; **Cancel** leaves it as it was.
- **Time zone**: the list of ready-made zones; the current one is green. Tap yours: it is saved
  at once. A zone set from the console that is not in the list is shown as *custom*.

## Command `time`

| Command | What it does |
|---------|--------------|
| `time` | Local date and time, zone, where the time comes from, state and temperature of the real-time clock |
| `time set 2026-12-05 21:30` | Sets the local date and time (seconds optional: `21:30:15`) |
| `time set @1796518418` | Sets the time in UTC, as seconds since 1970 (used by `tools/settime.py`) |
| `time zones` | The ready-made time zones, the current one marked `*` |
| `time zone 2` | Chooses one of them by number |
| `time zone <TZ>` | Any other zone, as a POSIX TZ string |

On the reference build:

```
mantis> time
  Time       2026-12-06 02:02:28
  Zone       Central Europe  (CET-1CEST,M3.5.0,M10.5.0/3)
  Source     real-time clock
  RTC        DS3231, running, 19.75 C
```

### From the PC, in one step

```sh
python tools/settime.py COM9                                  # Linux: /dev/ttyACM0
python tools/settime.py COM9 --zone "CET-1CEST,M3.5.0,M10.5.0/3"
```

The script sends the time at the start of a second: the clock is right to within a few
milliseconds of the PC.

### Time zones

| # | Zone | Places | POSIX TZ |
|---|------|--------|----------|
| 1 | UTC | Universal time, no summer time | `UTC0` |
| 2 | Central Europe | Italy, Germany, France, Spain | `CET-1CEST,M3.5.0,M10.5.0/3` |
| 3 | Western Europe | UK, Ireland, Portugal | `GMT0BST,M3.5.0/1,M10.5.0` |
| 4 | Eastern Europe | Greece, Romania, Finland | `EET-2EEST,M3.5.0/3,M10.5.0/4` |
| 5 | Moscow, Istanbul | UTC+3, no summer time | `MSK-3` |
| 6 | India | UTC+5:30 | `IST-5:30` |
| 7 | China, Singapore | UTC+8 | `CST-8` |
| 8 | Japan, Korea | UTC+9 | `JST-9` |
| 9 | Australia East | Sydney, Melbourne | `AEST-10AEDT,M10.1.0,M4.1.0/3` |
| 10 | US Eastern | New York, Miami, Toronto | `EST5EDT,M3.2.0,M11.1.0` |
| 11 | US Central | Chicago, Dallas, Mexico City | `CST6CDT,M3.2.0,M11.1.0` |
| 12 | US Mountain | Denver, Calgary | `MST7MDT,M3.2.0,M11.1.0` |
| 13 | US Pacific | Los Angeles, Seattle, Vancouver | `PST8PDT,M3.2.0,M11.1.0` |
| 14 | Brazil | Sao Paulo, UTC-3 | `BRT3` |

A POSIX TZ string gives the name and offset of standard time, then of summer time with the rules
of the change. The offset has the opposite sign of the usual notation: `CET-1` is one hour
**ahead** of UTC. The default is UTC.

## Status bar

The time appears in the status bar, as hours and minutes, once it is known.
