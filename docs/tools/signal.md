[Home](../../README.md) · [Documentation](../README.md)

# signal - per-AP signal timeline

Watches one access point's signal (RSSI) over time and draws it as a line, so you can see whether it
is steady, drifting or fading - useful while moving the device, checking an antenna, or watching a
link. Needs Wi-Fi. It is **passive**: it locks on the access point's channel and only listens. With an
**ESP32-C5** attached the lock and the RSSI sampling run on the C5 — 5 GHz networks included — and
the samples arrive over the link; a standalone S3 watches its own 2.4 GHz networks.
Source: [`src/tools/signal/`](../../src/tools/signal/); the buffer and its statistics are in
[`lib/MantisCore/src/mantis_signal`](../../lib/MantisCore/src/), with host tests
([`test/test_signal`](../../test/test_signal/)).

## How it works

Pick a network. The tool locks on its channel (it does not hop - a per-AP signal must stay on one
channel) and samples the strongest frame it hears from that access point every 250 ms, into a ring
buffer of 120 points (about 30 seconds). A moment with no frame leaves a gap in the line. The buffer
also gives the lowest, highest and average over the samples actually heard.

## Command `signal`

| Command | What it does |
|---------|--------------|
| `signal <bssid>` | Watches that access point (it must be in the scan table) |
| `signal` | Shows the current reading while watching |
| `signal stop` | Stops |

```
mantis> signal 02:00:5E:10:00:02
  watching "HomeNet" on channel 1
mantis> signal
  "HomeNet" ch 1: now -58, min -66, max -52, avg -59 (40 samples)
```

## Screen

**Signal**, in **Wi-Fi → Scan**: first a list of networks; tap one to watch it. The graph shows the
signal over the last ~30 seconds, with faint reference lines at -50 and -70 dBm and the current
value, lowest, highest and average. The line is coloured by strength (green, orange, red). **Back to
list** picks another.

## Notes

Receive only. Run `wifi scan` (or open the screen, which scans) first, so the network is in the
table. For walking straight toward one access point, the [Locate](locate.md) tool shows a large
meter instead. See [responsible use](../responsible-use.md).
