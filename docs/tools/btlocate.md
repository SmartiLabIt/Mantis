[Home](../../README.md) · [Documentation](../README.md)

# btlocate - find a Bluetooth tracker by its signal

Locks onto one Bluetooth device, usually a tracker you want to find, and shows its signal on a large
meter so you can walk toward it. It is the Bluetooth version of the Wi-Fi [Locate](locate.md) tool:
the number rises as you get closer. Needs Bluetooth LE. It is **passive**: it follows the address
through the [BLE scanner](blescan.md) and never transmits. Source:
[`src/tools/btlocate/`](../../src/tools/btlocate/).

## How it works

Pick a tracker from the ones in range (the same families the [Trackers](tracker.md) tool knows:
AirTag and Apple Find My, Samsung SmartTag, Tile, Chipolo, Google Find My). The tool then watches
every advertisement from that address, smooths the signal and keeps the best (closest) value seen.
Walking changes the signal: toward the tag it rises, away it falls, and a small arrow shows the
trend. It cannot give metres - walls and bodies change the reading - but it is enough to home in.

## Command `btlocate`

| Command | What it does |
|---------|--------------|
| `btlocate <address>` | Follows that Bluetooth address |
| `btlocate` | Shows the current signal while following |
| `btlocate stop` | Stops |

```
mantis> btlocate C3:00:11:22:33:44
  following C3:00:11:22:33:44. Walk around; the signal rises as you near it.
mantis> btlocate
  following C3:00:11:22:33:44: -62 dBm, best -48. 'btlocate stop' to end.
```

## Screen

**Tag Locate**, in **Bluetooth → Defense**: first a list of the trackers in range; tap one to follow
it. The meter shows the signal in large figures, a closeness word with a rising/falling arrow, a
bar, and the best (closest) value and the address. **Back to list** picks another.

## Notes

This is the step after the [Trackers](tracker.md) tool: that one tells you a tracker may be following
you, this one helps you find where it is. Receive only; it never connects to or touches the tracker.
See [responsible use](../responsible-use.md).
