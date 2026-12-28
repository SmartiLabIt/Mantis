[Home](../../README.md) · [Documentation](../README.md)

# locate - Find an access point by its signal

Helps you physically find one access point: it locks on the network's channel and shows how
strong its signal is, right now, on a large meter. Walk around and the number rises as you get
closer. Passive. Needs Wi-Fi (every board). With an **ESP32-C5** attached the lock and the RSSI sampling run
on the C5 (5 GHz networks included) and arrive over the link. Source:
[`src/tools/locate/`](../../src/tools/locate/).

## How it works

An access point you have scanned is chosen as the target. Mantis stays on that network's channel
and measures the signal of every frame from it, smoothed so the number moves steadily. It never
transmits; it only listens to the network you are looking for.

- The signal in dBm: closer to 0 is stronger. -40 is very close, -90 at the edge of range.
- The best (strongest) signal so far, the closest you have been.
- A word — Very close, Close, Near, Far — and an arrow that points up when you are getting closer.

A directional antenna makes it sharper: turn it and the signal peaks toward the access point.

## Command `locate`

| Command | What it does |
|---------|--------------|
| `locate <bssid>` | Starts following that access point (it must be in `wifi scan`) |
| `locate` | The current signal and the best so far |
| `locate stop` | Stops |

```
mantis> locate 02:00:5E:10:00:02
  locating "HomeNet" on channel 1. Walk around; the signal rises as you near it.
mantis> locate
  locating "HomeNet" on channel 1: -58 dBm, best -52
```

## Screen

**Locate**, in the **Wi-Fi** category: pick a network from the list, then a large meter shows the
signal, the closeness, the best so far and the channel. *Searching...* means the network is out of
range or has moved out of reach. Tap **Back to list** to pick another.

Use it to find your own access point, a hidden one you are allowed to look for, or a rogue access
point you have detected.
