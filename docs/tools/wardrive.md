[Home](../../README.md) · [Documentation](../README.md)

# wardrive - log access points with position (WiGLE CSV)

Logs the Wi-Fi access points around, each tagged with the GPS position and time, to a WigleWifi-1.4
CSV on the SD card - the format [wigle.net](https://wigle.net) and other maps import. Needs Wi-Fi, a
GPS fix and an SD card. With an **ESP32-C5** attached the Wi-Fi scan runs on the C5 (5 GHz included),
while the GPS and the SD card stay on the S3. Source:
[`src/tools/wardrive/`](../../src/tools/wardrive/); the CSV formatting
is in [`lib/MantisCore/src/mantis_wigle`](../../lib/MantisCore/src/), with host tests.

## How it works

The passive Wi-Fi scanner runs; once the GPS has a fix with a date and time, every new access point is
written as one CSV row (BSSID, SSID, security, time, channel, RSSI, latitude, longitude, altitude,
accuracy) into a timestamped file, `/mantis/wardrive/wardrive-<date>-<time>.csv`, on the card. Each BSSID is written once per session
(WiGLE keeps the best of repeated sightings). Nothing is logged until a fix is available, so an access
point is never written without a position.

**Exclusion zones.** Inside any of the GPS [exclusion zones](gps.md#exclusion-zones) no access point is
logged - for privacy around places like home; the status says *Exclusion zone (paused)*. The zones
belong to the GPS, shared with the [LoRa Logger](lora.md#logger), and are set on the GPS screen or from
here (**Zones**). **Points of interest** mark the current position to a separate file,
`/mantis/wardrive/poi.csv`.

## Command `wardrive`

| Command | What it does |
|---------|--------------|
| `wardrive` | Starts logging (if not running) and shows the file and count |
| `wardrive stop` | Stops and saves |
| `wardrive poi [label]` | Appends the current position to `/mantis/wardrive/poi.csv` |

The exclusion zones are set with `gps zone` (see [gps](gps.md#command-gps)).

```
mantis> gps zone here 150 Home
  zone Home added here, 150 m
mantis> wardrive
  logging to /mantis/wardrive/wardrive-20261208-193512.csv: 14 access point(s)
  stop | poi [label]   (exclusion zones: gps zone)
```

## Screen

**Wardrive**, in **Wi-Fi → Scan** (shown only with Wi-Fi, GPS and an SD card): the status (Waiting for
GPS fix / Logging / Exclusion zone), the number of access points logged, the GPS state and position,
the file name and the number of exclusion zones set. Two buttons:

- **POI** (with a fix) marks a point of interest here;
- **Zones** opens the exclusion zones panel, the same as on the GPS screen; Back returns to Wardrive,
  which keeps logging meanwhile.

Leaving the screen stops and saves.

## Notes

The scanner is passive; it logs what it hears with where it heard it. Use exclusion zones to keep
places you do not want mapped out of the file. Import the CSV at wigle.net, or open it in any mapping
tool. See [responsible use](../responsible-use.md).
