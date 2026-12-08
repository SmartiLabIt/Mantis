# nrf24 - 2.4 GHz activity view

Sweeps an nRF24L01+ across its 126 channels and shows where the 2.4 GHz band is busy - Wi-Fi, BLE,
drones, wireless mice and keyboards, not only Wi-Fi. Needs an nRF24L01+ on SPI. Source:
[`src/tools/nrf24/`](../../src/tools/nrf24/); the activity spectrum is in
[`lib/MantisCore/src/mantis_nrf24`](../../lib/MantisCore/src/), with host tests
([`test/test_nrf24`](../../test/test_nrf24/)); the low-level radio access is shared with the
[Mousejack](mousejack.md) tool in [`src/drivers/nrf24_radio`](../../src/drivers/).

## How it works

For each channel (2400 + channel MHz, so 2400-2525 MHz) the radio enters receive for a moment and the
tool reads its Received Power Detector, which is set when a carrier above about -64 dBm was present.
Sweeping every channel builds a per-channel activity level that rises on a hit and fades over sweeps,
so a steady carrier stands up as a bar while noise fades. The tool also maps a channel to the
overlapping 2.4 GHz Wi-Fi channel, to show where Wi-Fi sits. A few channels are swept per loop so the
sweep never blocks the interface.

## Command `nrf24`

| Command | What it does |
|---------|--------------|
| `nrf24` | Starts the scan (if not running) and shows the busiest channel and the active count |
| `nrf24 stop` | Stops |

```
mantis> nrf24
  sweeps 42, active channels 7
  busiest: channel 62 (2462 MHz), overlaps Wi-Fi ch 11, level 220/255
```

## Screen

**2.4 GHz**, in **Modules → 2.4 GHz**: a bar per channel across the band, taller where it is busier,
with dotted markers at Wi-Fi channels 1, 6 and 11 and the busiest channel, its frequency and its
Wi-Fi overlap below. The sweep runs while the screen is open.

## Notes

Receive only: it detects carriers, it does not transmit or decode traffic. The screen appears only
when the board profile has the nRF24 pins. The radio does one job at a time, so opening this while the
Mousejack detector runs switches the radio from one to the other. See
[responsible use](../responsible-use.md).
