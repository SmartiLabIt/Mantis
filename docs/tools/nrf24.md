[Home](../../README.md) · [Documentation](../README.md)

# nrf24 - 2.4 GHz activity view

Sweeps an nRF24L01+ across its 126 channels and shows where the 2.4 GHz band is busy - Wi-Fi, BLE,
drones, wireless mice and keyboards, not only Wi-Fi. Needs an nRF24L01+ on SPI. On Mantis the radio is
on the ESP32-C5, on the SPI backbone it shares with the W5500 and the CC1101 (see [Notes](#notes) and
the [wiring map](../hardware/wiring.md#nrf24l01-palna)); the tool runs
on the C5 and the S3 drives it over the board link, so the screen on the S3 renders the C5's spectrum
unchanged. Source: [`src/tools/nrf24/`](../../src/tools/nrf24/); the activity spectrum is in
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
| `nrf24 probe [n]` | Reads a register back `n` times (default 8) to confirm the radio answers on SPI |

```
mantis> nrf24
  sweeps 42, active channels 7
  busiest: channel 62 (2462 MHz), overlaps Wi-Fi ch 11, level 220/255
```

With the radio on the C5, run the commands on the C5 with the `c5` prefix (for example
`c5 nrf24 probe`), or the plain `nrf24` on the S3, which drives the C5 over the link.

## Screen

**Scan**, in **Modules → nRF24 → Scan**: a bar per channel across the band, taller where it is busier,
with dotted markers at Wi-Fi channels 1, 6 and 11 and the busiest channel, its frequency and its
Wi-Fi overlap below. The sweep runs while the screen is open.

It measures **energy**, not packets: it cannot tell who emits, only that a carrier is present on a
channel. Most of what it shows is 2.4 GHz Wi-Fi (the bars cluster around the Wi-Fi markers), plus
Bluetooth/BLE and any other 2.4 GHz device.

### Jammer detection

A broadband jammer lights up most of the band at once, unlike Wi-Fi/BLE which cluster on a few
channels. When a large fraction of the 126 channels is active at a high level, the screen shows a red
**JAMMER?** warning. The threshold is set so ordinary Wi-Fi/BLE traffic does not trip it (host-tested
in [`test/test_nrf24`](../../test/test_nrf24/)). This is detection only, on screen - acting on it over
the wired link (the jammer blocks 2.4 GHz but not Ethernet) is a future idea, held back by the C5's one
shared SPI host (the nRF24 and the W5500 cannot run at the same instant).

## Notes

Receive only: it detects carriers, it does not transmit or decode traffic. The screen appears only
when the board profile has the nRF24 pins. The radio does one job at a time, so opening this while the
Mousejack detector runs switches the radio from one to the other.

On the C5 the nRF24 shares the one SPI host with the W5500 Ethernet controller (and the CC1101), and
only one driver can own it. So the 2.4 GHz tools and the [wired Ethernet](ethernet.md) are mutually
exclusive: starting a 2.4 GHz scan takes the bus from the W5500 (the wired link goes down), and
bringing the wired link up takes it back (the scan stops). Each takes the bus cleanly from the other;
they just do not run at once.

See [responsible use](../responsible-use.md).
