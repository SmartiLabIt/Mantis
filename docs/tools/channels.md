[Home](../../README.md) · [Documentation](../README.md)

# channels - 2.4 GHz channel congestion map

Shows how crowded each 2.4 GHz Wi-Fi channel is and which one to use. 2.4 GHz channels are 5 MHz
apart but about 20 MHz wide, so a channel overlaps its neighbours within roughly ±4; only **1, 6 and
11** do not overlap each other. This tool counts the access points on each channel, weighs in the
overlap, and points to the freest of 1, 6 and 11. Needs Wi-Fi. It is **passive**: a filtered view of
the [Wi-Fi scanner](wifiscan.md), it never transmits; with an **ESP32-C5** attached the underlying
scan runs on the C5. (The chart covers the 2.4 GHz channels.) Source:
[`src/tools/channels/`](../../src/tools/channels/); the scoring is in
[`lib/MantisCore/src/mantis_channels`](../../lib/MantisCore/src/), with host tests
([`test/test_channels`](../../test/test_channels/)).

## How it works

For each channel 1–13 the tool counts the access points the scanner heard there. A channel's
congestion is the overlap-weighted sum: an access point counts fully on its own channel and less on
channels further away (to zero beyond ±4). The recommended channel is whichever of 1, 6 and 11 has
the lowest congestion. This is for 2.4 GHz; 5 GHz channels do not overlap and will be handled
separately.

## Command `channels`

| Command | What it does |
|---------|--------------|
| `channels` | Lists the access points and congestion per channel, and the best channel |
| `channels start` | Starts the Wi-Fi scanner and keeps watching |
| `channels stop` | Stops the scanner |

```
mantis> channels
  9 access points on 2.4 GHz; best channel: 11
  ch 1    4 AP  score 26
  ch 6    3 AP  score 19
  ch 11   2 AP  score 11  <- freest
  ...
```

## Screen

**Channels**, in **Wi-Fi → Scan**: a bar per channel, its height the number of access points, its
colour the congestion (cyan low, orange, red high); the best channel's bar is in the accent colour,
with "Best channel: N" at the top. **Stop / Scan** stops or restarts the scanner.

## Notes

The map reflects the access points around, not live airtime: a channel with few but busy networks
can still be slow. For a feel of live activity per channel, the [packet monitor](monitor.md) shows
frames per second as it hops. See [responsible use](../responsible-use.md).
