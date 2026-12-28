[Home](../../README.md) · [Documentation](../README.md)

# beacon - iBeacon and Eddystone decoder

Decodes the **iBeacon** and **Eddystone** advertisements around. These are the two common beacon
formats: a small transmitter announces an identity (and, for Eddystone, sometimes a URL) that apps
use for location and context. This tool reads them and shows what they carry. Needs Bluetooth LE. It
is **passive**: it watches through the [BLE scanner](blescan.md) and never transmits. Source:
[`src/tools/beacon/`](../../src/tools/beacon/); the decoding is in
[`lib/MantisCore/src/mantis_beacon`](../../lib/MantisCore/src/), with host tests
([`test/test_beacon`](../../test/test_beacon/)).

## How it works

The tool observes every advertisement the BLE scanner hands over and decodes the beacon frames:

| Format | Carries |
|--------|---------|
| **iBeacon** (Apple manufacturer data) | a 128-bit UUID, a major and a minor number, the measured power at 1 m |
| **Eddystone-URL** (service `0xFEAA`) | a short URL (the compact Eddystone encoding is expanded) |
| **Eddystone-UID** | a 10-byte namespace and a 6-byte instance |
| **Eddystone-TLM** | telemetry (shown as such) |

It keeps one record per address, with the last signal.

## Command `beacon`

| Command | What it does |
|---------|--------------|
| `beacon` | Lists the beacons decoded so far |
| `beacon start` | Starts the BLE scanner and watches |
| `beacon stop` | Stops |
| `beacon clear` | Empties the list |

```
mantis> beacon
  2 beacons
  C3:00:00:00:00:01  -55 dBm  iBeacon fda50693-a4e2-4fb1-afcf-c6eb07647825  1/42
  D8:01:02:03:04:05  -70 dBm  URL https://smartilab.it/
```

## Screen

**Beacons**, in **Bluetooth → Scan**: each row is a beacon with its format and a short descriptor
(the UUID ends and major/minor for iBeacon, the URL for Eddystone-URL). Tap a row for the full UUID
or URL, the numbers and the measured power. **Pause / Scan** stops or restarts the scanner.

## Notes

The decoder only reads what a beacon broadcasts; it sends nothing. A URL in an Eddystone beacon is
a link the beacon advertises, not one that is opened. See [responsible use](../responsible-use.md).
