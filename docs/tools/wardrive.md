# wardrive - log access points with position (WiGLE CSV)

Logs the Wi-Fi access points around, each tagged with the GPS position and time, to a WigleWifi-1.4
CSV on the SD card - the format [wigle.net](https://wigle.net) and other maps import. Needs Wi-Fi, a
GPS fix and an SD card. With an **ESP32-C5** attached the Wi-Fi scan runs on the C5 (5 GHz included),
while the GPS and the SD card stay on the S3. Source:
[`src/tools/wardrive/`](../../src/tools/wardrive/); the CSV formatting
is in [`lib/MantisCore/src/mantis_wigle`](../../lib/MantisCore/src/) and the zone geometry in
[`mantis_geo`](../../lib/MantisCore/src/), both with host tests.

## How it works

The passive Wi-Fi scanner runs; once the GPS has a fix with a date and time, every new access point is
written as one CSV row (BSSID, SSID, security, time, channel, RSSI, latitude, longitude, altitude,
accuracy) into a timestamped file in `/mantis` on the card. Each BSSID is written once per session
(WiGLE keeps the best of repeated sightings). Nothing is logged until a fix is available, so an access
point is never written without a position.

**Exclusion zones.** A zone is a centre and a radius, kept on the device. Inside any zone no access
point is logged - for privacy around places like home. The [LoRa Logger](lora.md#logger) uses the same
zones: inside one its rows carry no position. **Points of interest** mark the current position to a
separate file.

## Command `wardrive`

| Command | What it does |
|---------|--------------|
| `wardrive` | Starts logging (if not running) and shows the file and count |
| `wardrive stop` | Stops and saves |
| `wardrive zone` | Lists the exclusion zones |
| `wardrive zone add <lat> <lon> <m>` | Adds a zone at those coordinates |
| `wardrive zone here <m>` | Adds a zone centred on the current fix |
| `wardrive zone clear` | Removes all zones |
| `wardrive poi [label]` | Appends the current position to `/mantis/poi.csv` |

```
mantis> wardrive zone here 150
  exclusion zone added at the current position
mantis> wardrive
  logging to /mantis/wardrive-20261208-193512.csv: 14 access point(s)
  stop | zone [...] | poi [label]
```

## Screen

**Wardrive**, in **Wi-Fi → Scan** (shown only with Wi-Fi, GPS and an SD card): the status (Waiting for
GPS fix / Logging / Exclusion zone), the number of access points logged, the GPS state and position,
and the file name. Leaving the screen stops and saves.

## Notes

The scanner is passive; it logs what it hears with where it heard it. Use exclusion zones to keep
places you do not want mapped out of the file. Import the CSV at wigle.net, or open it in any mapping
tool. See [responsible use](../responsible-use.md).
