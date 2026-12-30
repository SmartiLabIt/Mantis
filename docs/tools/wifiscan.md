[Home](../../README.md) · [Documentation](../README.md)

# wifiscan - Wi-Fi scanner

Lists the Wi-Fi access points around: name (SSID), address (BSSID), channel, signal, security
and radio standards. Needs Wi-Fi (every board). Source:
[`src/tools/wifiscan/`](../../src/tools/wifiscan/).

## How it listens

The scan is **passive**: on each channel the radio only listens for the beacons that every
access point broadcasts about ten times a second, then moves to the next channel. Mantis never
sends a probe request, so it is not seen by the networks it lists.

- One pass over the 13 channels at 2.4 GHz takes about two seconds (150 ms per channel). With an
  **ESP32-C5** attached the scan runs on the C5 and covers the **5 GHz channels too** (so a pass
  takes longer), streaming the networks to the S3 over the link; the screen shows a spinner while it
  runs. A standalone S3 scans its own 2.4 GHz band.
- The scanner repeats the passes and keeps a table of up to 200 access points, with the last and
  the best signal, when each was first and last heard, and in how many passes.
- An access point not heard for 30 seconds is shown as gone (dimmed); it stays in the table, and
  in the saved file, until the table is full or cleared.
- Hidden networks broadcast beacons with an empty name: they are listed as *(hidden)*.

The scanner and the [packet monitor](monitor.md) share the Wi-Fi radio: starting one stops the
other.

A longer listening time per channel finds weak networks that a short one misses, at the cost of
slower passes: `wifi dwell 400` listens 400 ms on each channel (50 to 1500 ms; 150 by default,
back to it at every restart).

## Command `wifi`

| Command | What it does |
|---------|--------------|
| `wifi` | The table: signal, channel, security, BSSID, SSID |
| `wifi scan` | One pass, then the table |
| `wifi start` | Scans continuously, in the background |
| `wifi stop` | Stops, and turns the Wi-Fi radio off |
| `wifi save` | Saves the table as CSV on the SD card |
| `wifi clear` | Empties the table |
| `wifi dwell [ms]` | Shows or sets the listening time per channel |

```
mantis> wifi scan
  stopped, 1 passes, 4 networks
   #  dBm   ch  security     BSSID              SSID
   1   -69    1  WPA2/WPA3    02:00:5E:10:00:02  HomeNet
   2   -70    1  WPA2         02:00:5E:10:00:01  (hidden)
   3   -81    1  WPA2         02:00:5E:10:00:03  DIRECT-Printer
   4   -97    1  WPA/WPA2     02:00:5E:10:00:04  HomeNet_EXT
```

The signal is in dBm: -50 is very strong, -70 good, -85 weak, -95 at the limit.

## Screen

**Wi-Fi** in the menu starts the scanner; going back to the menu stops it. Each row shows the
name, the channel and the security (*Open* networks in orange), the signal in dBm and as bars.

| Button | Action |
|--------|--------|
| ▲ ▼ | Previous or next page |
| Pause / Scan | Stops or restarts the scanner, keeping the table |
| Save | Saves the table on the SD card; the file name appears at the top |

Tap a row for the details of that access point: BSSID, channel and band, signal now and best,
security, standards (802.11b/g/n/ax...), WPS, first and last heard. Tap again to go back.

## Saved file

`/mantis/wifi-<date>-<time>.csv` on the SD card (see [clock](clock.md) for the time), one line
per access point. `sd cat <file>` shows it on the console. A file saved before the time was set,
on the reference build:

```
mantis> sd cat /mantis/wifi-boot-18.csv
bssid,ssid,channel,band,rssi_last,rssi_best,security,standards,wps,first_seen,last_seen,heard
02:00:5E:10:00:01,"",1,2.4 GHz,-70,-70,WPA2,802.11b/g/n,no,+14s,+14s,1
02:00:5E:10:00:02,"HomeNet",1,2.4 GHz,-70,-70,WPA2/WPA3,802.11b/g/n,yes,+14s,+14s,1
02:00:5E:10:00:03,"DIRECT-Printer",1,2.4 GHz,-80,-80,WPA2,802.11g/n,yes,+14s,+14s,1
```

Before the time is set, the file is named `wifi-boot-<seconds since start>.csv` and the times are
seconds since start (`+14s`); afterwards they are local date and time (`2026-12-05 21:40:12`).
A hidden network has an empty name.
