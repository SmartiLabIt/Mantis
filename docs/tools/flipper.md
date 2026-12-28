[Home](../../README.md) · [Documentation](../README.md)

# flipper - Flipper Zero detector

Finds [Flipper Zero](https://flipperzero.one/) devices nearby. A Flipper Zero is a pocket multi-tool
for radio and access-control work; over Bluetooth LE it advertises with the name `Flipper <name>`.
This tool reads the devices the [BLE scanner](blescan.md) has found and lists the Flippers among
them, with their signal, so one in range is easy to spot and, by signal, to walk toward. Needs
Bluetooth LE. It is **passive**: it listens through the BLE scanner and never transmits. Source:
[`src/tools/flipper/`](../../src/tools/flipper/); the name recognition is in
[`lib/MantisCore/src/mantis_flipper`](../../lib/MantisCore/src/), with host tests
([`test/test_flipper`](../../test/test_flipper/)).

## How it works

The BLE scanner keeps the local name each device advertises. A device whose name begins with
`Flipper` followed by a separator (or nothing) is taken as a Flipper Zero, and the text after the
prefix is its unit name. Only devices heard in the last 30 seconds are listed, so the list reflects
what is in range now.

A Flipper advertises its name only while its Bluetooth is **on and not connected** to a phone. The
`Flipper` prefix is fixed in the stock firmware; a custom firmware can change the name, so a Flipper
renamed that way will not be recognised. This is a best-effort signature, not a certainty.

## Command `flipper`

| Command | What it does |
|---------|--------------|
| `flipper` | Lists the Flippers in range now, strongest signal first |
| `flipper start` | Starts the BLE scanner and keeps watching |
| `flipper stop` | Stops the scanner |

```
mantis> flipper
  1 Flipper nearby
  "Flipper Ub3rd00d"  E2:4C:...:A1  -58 dBm  34s here
```

## Screen

**Flipper**, in **Bluetooth → Defense**: each row is a Flipper with its name, address and signal.
Tap a row for the address, the unit name, the signal, how long it has been around and how many
advertisements were heard. **Pause / Scan** stops or restarts the scanner. The signal reading helps
you walk toward it.

## Notes

The detector reports; it never transmits. It finds a Flipper by the name it advertises, not by what
it is doing: a Flipper can also be used to broadcast floods of fake Bluetooth advertisements, which
show up as a burst of devices in the [BLE scanner](blescan.md) rather than here. See
[responsible use](../responsible-use.md).
