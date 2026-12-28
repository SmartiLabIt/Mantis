[Home](../../README.md) · [Documentation](../README.md)

# pwnagotchi - Pwnagotchi detector

Finds [Pwnagotchi](https://pwnagotchi.ai/) units nearby. A Pwnagotchi is a small battery device
that listens for WPA handshakes and PMKIDs to collect them. Units announce themselves to each other
with Wi-Fi beacon frames that carry a custom information element (ID 222) holding a JSON object: the
unit's name, its version and how many handshakes it has captured. This tool reads those beacons, so
you know a handshake-collecting device is in range. Needs Wi-Fi (every board). It is **passive** and
never transmits. With an **ESP32-C5** attached the detector runs on the C5 (5 GHz included) and
streams the units to the S3 over the link. Source:
[`src/tools/pwnagotchi/`](../../src/tools/pwnagotchi/); the parsing is in
[`lib/MantisCore/src/mantis_pwnagotchi`](../../lib/MantisCore/src/), with host tests
([`test/test_pwnagotchi`](../../test/test_pwnagotchi/)).

## How it works

The detector hops over the channels in promiscuous mode and looks at beacon frames. A beacon that
carries an ID-222 element whose JSON has the Pwnagotchi keys (`pwnd_tot`, `pwnd_run` or
`grid_version`) is taken as a unit's advertisement. The detector keeps one record per source
address, with:

| Field | From the advertisement |
|-------|------------------------|
| Name | the unit's name |
| Version | the Pwnagotchi version |
| Handshakes | `pwnd_tot` (whole life) and `pwnd_run` (current session) |
| Signal, channel | where the beacon was heard |
| First / last seen | when the unit was first and last heard |

A record stops being counted as present when no beacon has been heard from it for 30 seconds; it
stays in the list, marked as stale, until the list is cleared.

The advertisement is not tied to any real network: it is the unit broadcasting its own state. The
beacon is not encrypted, so the fields are read as sent; a unit can be configured with any name.

## Command `pwnagotchi`

| Command | What it does |
|---------|--------------|
| `pwnagotchi` | Lists the units heard and the current state |
| `pwnagotchi start` | Listens on every channel |
| `pwnagotchi start <n>` | Listens on channel `n` only |
| `pwnagotchi stop` | Stops |
| `pwnagotchi clear` | Empties the list |

```
mantis> pwnagotchi
  listening, hopping, now on channel 6
  42 advertisement beacons, 1 unit
  "preppy"  DE:AD:BE:EF:12:34  pwnd 128 (run 3)  v1.5.5  ch 6  -57 dBm  2s ago
```

## Screen

**Pwnagotchi**, in **Wi-Fi → Defense**: each row is a unit, with its name, how many handshakes it
reports and its signal; a unit heard in the last 30 seconds is shown in colour, an older one dimmed.
Tap a row for the address, version, handshake totals, channel and when it was first and last heard.
**Pause / Scan** stops or restarts the listening.

## Notes

The detector reports; it never transmits. A Pwnagotchi in range is collecting handshakes from the
Wi-Fi around it, including yours: the way to keep a network out of reach is 802.11w (PMF) and a
strong passphrase. The name and totals a unit broadcasts are self-reported and can be set to
anything. See [responsible use](../responsible-use.md). The [packet monitor](monitor.md) and the
[handshake sniffer](eapol.md) cover the capture side of the same handshakes.
