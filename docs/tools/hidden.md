[Home](../../README.md) · [Documentation](../README.md)

# hidden - hidden-SSID revealer

Reveals the names of **hidden** Wi-Fi networks. A hidden network sends its beacons with an empty name
(SSID), so it does not show its name in a normal scan. But the name still travels in the clear in
other frames: a **probe response** (an access point answering a device that asked for it by name) and
an **(re)association request** (a device joining the network) both carry the SSID next to the access
point's address. This tool watches those frames and fills in the name. Needs Wi-Fi. It is
**passive**: it only listens. With an **ESP32-C5** attached it runs on the C5 (5 GHz included) and
streams the revealed names to the S3 over the link. Source:
[`src/tools/hidden/`](../../src/tools/hidden/); the parsing is
in [`lib/MantisCore/src/mantis_hidden`](../../lib/MantisCore/src/), with host tests
([`test/test_hidden`](../../test/test_hidden/)).

## How it works

Listening in promiscuous mode over the channels, the tool notes every access point that beacons with
an empty SSID (a hidden network), and reads the SSID out of the probe responses and association
requests. When one of those names an access point already seen hidden, its name is revealed. The name
shows only once some device probes the network or joins it; until then it stays "(not revealed yet)".
Mantis does not transmit to force this - the deauth tool, on a network you may test, can make a device
reconnect, which produces an association request.

## Command `hidden`

| Command | What it does |
|---------|--------------|
| `hidden` | Lists the hidden access points and any names revealed |
| `hidden start` | Listens on every channel |
| `hidden start <n>` | Listens on channel `n` only |
| `hidden stop` | Stops |
| `hidden clear` | Empties the list |

```
mantis> hidden
  2 hidden access points, 1 revealed
  02:00:5E:10:00:01  ch 1    MyHomeNet
  A0:B1:C2:D3:E4:F5  ch 6    (not revealed yet)
```

## Screen

**Hidden SSIDs**, in **Wi-Fi → Scan**: each row is a hidden access point - its revealed name in the
accent colour, or "(hidden)" while still unknown, with its BSSID and channel. Tap a row for the
detail. **Stop / Scan** stops or restarts the listening.

## Notes

A hidden SSID is not a security measure - the name leaks the moment a device uses the network. This
tool only reads what is already in the air. See [responsible use](../responsible-use.md).
