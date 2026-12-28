[Home](../../README.md) · [Documentation](../README.md)

# eviltwin - evil-twin detector

Finds access points that impersonate a network by its name. An **evil twin** is a rogue access
point that announces the same network name (SSID) as a real one, to lure devices onto it and read
or change their traffic. Needs Wi-Fi (every board). Source:
[`src/tools/eviltwin/`](../../src/tools/eviltwin/); the detection is in
[`lib/MantisCore/src/mantis_eviltwin`](../../lib/MantisCore/src/), with host tests
([`test/test_eviltwin`](../../test/test_eviltwin/)).

## How it works

The detector is **passive**: it reads the access points the [Wi-Fi scanner](wifiscan.md) has seen
and groups them by name. When two or more access points share a name, it compares them and reports
a mismatch:

| Reason | What it means | Confidence |
|--------|---------------|------------|
| **Open copy of a protected network** | The name is offered open by one access point and protected by another: a fake copy without the password | High |
| **Weaker security than its twin** | The name is offered with weaker encryption (WEP or WPA) than its twin | Medium |
| **Several access points share this name** | The name is on several access points with the same security | Low: usually a mesh or a repeater |

The first two are strong signs of an evil twin, because a real multi-access-point network (a mesh)
uses the **same** security on every access point. The third is shown for awareness: it is normal
for a mesh, but it is also where a careful look belongs.

For each finding the detector keeps the **suspect** (the weaker or closest copy) and a genuine
reference access point, with their BSSID, security and channel. With an **ESP32-C5** attached it
reads the C5's dual-band scan, so it compares networks across **2.4 and 5 GHz**; a standalone S3
sees only its own 2.4 GHz band.

## Command `eviltwin`

| Command | What it does |
|---------|--------------|
| `eviltwin` | Analyses the networks seen now and lists the mismatches |
| `eviltwin start` | Starts the Wi-Fi scanner and keeps watching |
| `eviltwin stop` | Stops the scanner |

Run `wifi scan` (or `eviltwin start`) first, so there are access points to compare.

```
mantis> eviltwin
  1 network shares a name with a mismatch
  (watching: the Wi-Fi scanner is running)
  [!!] "Cafe-Guest"  (2 APs): Open copy of a protected network
        suspect 02:11:22:33:44:55  Open  ch 6  -48 dBm
        other   A0:B1:C2:D3:E4:F5  WPA2  ch 6
```

`[!!]` is a high-confidence finding, `[! ]` medium, `[ i]` informational.

## Screen

**Evil Twin**, in **Wi-Fi → Defense**: each row is a name with a mismatch, coloured by confidence
(red, orange, cyan), with the reason and how many access points share the name. Tap a row for the
suspect and the genuine access point: their BSSID, security and channel. **Pause / Scan** stops or
restarts the scanner.

## Notes

The detector reports; it never acts. Seeing a copy of your network's name near you is worth
attention: do not join the open or weaker one, and check where it is. See
[responsible use](../responsible-use.md). The [packet monitor](monitor.md) also raises an evil-twin
alert while it watches a channel; this tool keeps a steady, named list.
