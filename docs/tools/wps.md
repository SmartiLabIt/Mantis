[Home](../../README.md) · [Documentation](../README.md)

# wps - WPS audit

Lists the access points around that leave **Wi-Fi Protected Setup (WPS)** on. WPS lets a device join
a network without the passphrase, through a button or an 8-digit PIN; the PIN method is a known weak
point (it can be guessed offline), so it is worth knowing which access points advertise WPS. Needs
Wi-Fi. It is **passive**: it is a filtered view of the [Wi-Fi scanner](wifiscan.md), which already
reads the WPS flag from the beacons, and never transmits — so with an **ESP32-C5** attached it covers
the C5's dual-band scan (5 GHz included). Source: [`src/tools/wps/`](../../src/tools/wps/).

## How it works

The Wi-Fi scanner records, for each access point, whether its beacon advertises WPS. This tool shows
only those access points, heard in the last little while, with their security, channel and signal.
It reports; it does not test or attack WPS.

## Command `wps`

| Command | What it does |
|---------|--------------|
| `wps` | Lists the access points with WPS on |
| `wps start` | Starts the Wi-Fi scanner and keeps watching |
| `wps stop` | Stops the scanner |

Run `wifi scan` (or `wps start`) first, so there are access points to list.

```
mantis> wps
  2 access points with WPS on
  A0:B1:C2:D3:E4:F5 ch 6   WPA2        -52 dBm  Home-5G
  12:34:56:78:9A:BC ch 11  WPA/WPA2    -71 dBm  OldRouter
```

## Screen

**WPS**, in **Wi-Fi → Scan**: each row is an access point with WPS on - its name, security, channel
and signal, in orange. Tap a row for the BSSID and a note. **Stop / Scan** stops or restarts the
scanner.

## Notes

Leaving WPS on, above all its PIN method, is a risk on a network you own. The fix is on the router:
turn WPS (or at least its PIN) off. This tool only tells you which access points advertise it; it
does not try the PIN. See [responsible use](../responsible-use.md).
