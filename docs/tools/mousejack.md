# mousejack - wireless mouse/keyboard dongle detector

Detects the 2.4 GHz nRF24 dongles of wireless mice and keyboards (Logitech, Microsoft and others)
nearby. Needs an nRF24L01+ on SPI. **Passive**: it listens and lists, it does not inject. On Mantis the
radio is on the ESP32-C5, which shares its single SPI host with the W5500 (see [Notes](#notes)); the
tool runs on the C5 and the S3 drives it over the board link, so the screen on the S3 renders the C5's
device table unchanged. Source:
[`src/tools/mousejack/`](../../src/tools/mousejack/); the packet validation and the device table are
in [`lib/MantisCore/src/mantis_mousejack`](../../lib/MantisCore/src/), with host tests
([`test/test_mousejack`](../../test/test_mousejack/)); the radio access is shared with the
[2.4 GHz scanner](nrf24.md).

## How it works

Wireless mice and keyboards use nRF24 Enhanced ShockBurst. The tool puts the radio in promiscuous mode
with CRC disabled and hops the band, reading 32-byte candidates. Most are noise; a candidate is a real
packet only when its trailing CRC-16 checks out over the address, control field and payload - the
filter that turns radio noise into actual devices. Validated packets go into a table deduped by
address, with the channel seen and a packet count. The CRC-16 and the table are host-tested; the
promiscuous capture is confirmed on hardware.

## Command `mousejack`

| Command | What it does |
|---------|--------------|
| `mousejack` | Starts the detector (if not running) and lists the dongles seen |
| `mousejack stop` | Stops |

```
mantis> mousejack
  listening ch 42, 2 device(s):
   AA:BB:CC:DD:EE  ch 42  7 pkt  len 10
   11:22:33:44:55  ch 17  3 pkt  len 22
```

## Screen

**Mousejack**, in **Modules → Mousejack**: the channel being listened on, the count, and a row per
dongle with its address, channel and packet count. The capture runs while the screen is open.

## Notes

Detection only - it reports that a dongle is present and active, it does not read the keystrokes or
inject any. The screen appears only when the board profile has the nRF24 pins. The radio does one job
at a time, so opening this while the [2.4 GHz scanner](nrf24.md) runs switches the radio from one to
the other.

On the C5 the nRF24 shares the one SPI host with the W5500 Ethernet controller, and only one driver can
own it. So the 2.4 GHz tools and the [wired Ethernet](ethernet.md) are mutually exclusive: starting the
detector takes the bus from the W5500 (the wired link goes down), and bringing the wired link up takes
it back (the detector stops). Each takes the bus cleanly from the other; they just do not run at once.

See [responsible use](../responsible-use.md).
