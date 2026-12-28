[Home](../../README.md) · [Documentation](../README.md)

# blespam - Bluetooth LE spam detector

Detects floods of fake Bluetooth LE advertisements: the pop-up spam some tools send to phones and
watches around them (Apple proximity pairing / "Sour Apple", Microsoft Swift Pair, Samsung pop-ups,
Google Fast Pair). Needs Bluetooth LE. It is **passive**: it listens through the
[BLE scanner](blescan.md) and never transmits. Source: [`src/tools/blespam/`](../../src/tools/blespam/);
the classification and the levels are in
[`lib/MantisCore/src/mantis_blespam`](../../lib/MantisCore/src/), with host tests
([`test/test_blespam`](../../test/test_blespam/)).

## How it works

A spam flood is not one odd advertisement but a **churn** of them: the tool cycles through many
random addresses in seconds, each carrying the same vendor pop-up payload. A normal device keeps one
address and advertises steadily. So the signal is the **number of distinct advertisers** in one
vendor family seen recently. The tool counts, per family, the fresh devices the scanner has heard:

| Family | Recognised by |
|--------|---------------|
| Apple pop-up | manufacturer company `0x004C` (proximity pairing / Continuity) |
| Microsoft Swift Pair | manufacturer company `0x0006` |
| Samsung pop-up | manufacturer company `0x0075` |
| Google Fast Pair | service `0xFEAA` or `0xFE2C` |

| Count in one family | Level |
|---------------------|-------|
| up to 7 | None (normal: a few real devices use these too) |
| 8 to 15 | Possible |
| 16 or more | Flood |

It is a heuristic: a busy place with many real Apple or Samsung devices can reach "Possible". A
sudden "Flood" in one family, especially where there were none, is the mark of a spam tool.

## Command `blespam`

| Command | What it does |
|---------|--------------|
| `blespam` | Shows the count and level for each family now |
| `blespam start` | Starts the BLE scanner and keeps watching |
| `blespam stop` | Stops the scanner |

```
mantis> blespam
  BLE SPAM FLOOD
  Apple pop-up            28 advertisers  Flood
  Microsoft Swift Pair     0 advertisers  None
  Samsung pop-up           0 advertisers  None
  Google Fast Pair         1 advertisers  None
```

## Screen

**BLE Spam**, in **Bluetooth → Defense**: a banner with the worst level, then one row per family with
the count and level, coloured (red flood, orange possible). **Pause / Scan** stops or restarts the
scanner.

## Notes

The detector reports; it never sends any advertisement itself. Bluetooth spam is on the list of
things Mantis [does not do](../responsible-use.md) and detects instead. The [BLE scanner](blescan.md)
shows the devices one by one; this tool is the summary that makes a flood obvious.
