[Home](../../README.md) · [Documentation](../README.md)

# tracker - Bluetooth tracker monitor

Watches for Bluetooth trackers that may be travelling with you. A tracker (Apple AirTag and Find My,
Samsung SmartTag, Tile, Chipolo, Google Find My) is a small tag whose owner locates it through other
people's phones. One that is away from its owner and stays near you for a long time has the shape of
a tag someone has slipped into your bag or car. Needs Bluetooth LE. It is **passive**: it listens
through the [BLE scanner](blescan.md) and never transmits. Source:
[`src/tools/tracker/`](../../src/tools/tracker/); the rating is in
[`lib/MantisCore/src/mantis_tracker`](../../lib/MantisCore/src/), with host tests
([`test/test_tracker`](../../test/test_tracker/)).

## How it works

The BLE scanner already recognises the tracker families and marks the ones that advertise they are
away from their owner. This tool reads those trackers and rates each one by how long it has been
around and whether it is separated from its owner:

| Level | What it means | Confidence |
|-------|---------------|------------|
| **Following you?** | Away from its owner and heard steadily for a long time (5 minutes by default) | High |
| **Lingering nearby** | Around for a while (2 minutes), or separated but not yet for long | Medium |
| **Nearby** | A tracker is in range | Low |

A tracker heard only a few times, or not heard for the last minute, is kept at **Nearby**: a brief
blip is not a shadow.

A scanner sitting on one spot cannot prove a tracker is *moving* with you; it can only tell that a
separated tracker has stayed in range. The high level is therefore a prompt to look, not a verdict.
To tell a real shadow from a tracker that simply lives nearby (a neighbour's, one in a parked car),
carry the device with you for a while: a tag travelling with you stays; one left behind drops away.

## Command `tracker`

| Command | What it does |
|---------|--------------|
| `tracker` | Lists the trackers seen now, most worrying first |
| `tracker start` | Starts the BLE scanner and keeps watching |
| `tracker stop` | Stops the scanner |

```
mantis> tracker
  2 trackers, 1 worth a look
  [!!] Apple Find My    C3:2A:...:9F  Following you?, away from owner  420s here  -62 dBm
  [ i] Tile             D8:91:...:04  Nearby  12s here  -77 dBm
```

`[!!]` is a high-level finding, `[! ]` medium, `[ i]` informational.

## Screen

**Trackers**, in **Bluetooth → Defense**: each row is a tracker, coloured by level (red, orange,
cyan), with its family and whether it is away from its owner. Tap a row for the address, the name if
it advertises one, how long it has been around, how many advertisements were heard and the signal.
**Pause / Scan** stops or restarts the scanner.

## Notes

The detector reports; it never transmits. If a tracker follows you and you did not put it there, the
tracker's own maker has an app and a procedure to find and disable it; this tool tells you one is
worth looking for and, through the signal, roughly how close it is. See
[responsible use](../responsible-use.md). The [BLE scanner](blescan.md) shows the full list of
Bluetooth devices around, trackers included.
