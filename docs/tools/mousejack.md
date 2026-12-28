[Home](../../README.md) · [Documentation](../README.md)

# mousejack - wireless mouse/keyboard dongles: detect, capture, inject

Detects the 2.4 GHz nRF24 dongles of wireless mice and keyboards (Logitech, Microsoft and others)
nearby, **captures** their packets to the SD card, and can **inject** keystrokes into a vulnerable one
(the MouseJack attack). Needs an nRF24L01+ on SPI. On Mantis the radio is on the ESP32-C5, on the SPI
backbone it shares with the W5500 and the CC1101 (see [Notes](#notes)); the tool runs on the C5 and
the S3 drives it over the board link, so the screen on the S3 renders the C5's device table
unchanged. Source:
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
| `mousejack inject <addr> <ch> <text>` | Transmit `text` as HID keystrokes to the dongle at `addr` on channel `ch` |

```
mantis> mousejack
  listening ch 42, 2 device(s):
   AA:BB:CC:DD:EE  ch 42  7 pkt  len 10
   11:22:33:44:55  ch 17  3 pkt  len 22
```

## Screen

**Mousejack**, in **Modules → nRF24 → Mousejack**: the channel listened on, the count, and a row per
dongle with its address, channel and packet count. Tap a row to select a dongle, then:

- **Inject** - type the keystrokes on the [on-screen keyboard](../ui.md#on-screen-keyboard); the C5
  transmits them as HID key frames to the selected dongle.
- **Capture** - record the captured packets to **/mantis/nrf24** (a `REC` counter shows the count; tap
  again to stop and save). Each packet is logged with its channel, address and raw bytes.

## Notes

Injection works only on receivers that accept **unencrypted keystrokes** - the classic MouseJack flaw,
present on many Logitech Unifying and some other dongles, but patched on newer ones. It uses the
Logitech Unifying unencrypted HID keyboard frame; it is blind (no acknowledgement) and best-effort -
confirm it on your target hardware. The radio does one job at a time, so opening this while the
[2.4 GHz scanner](nrf24.md) runs switches the radio from one to the other.

On the C5 the nRF24 shares the one SPI host with the W5500 Ethernet controller (and the CC1101), and
only one driver can own it. So the 2.4 GHz tools and the [wired Ethernet](ethernet.md) are mutually
exclusive: starting the detector takes the bus from the W5500 (the wired link goes down), and
bringing the wired link up takes it back (the detector stops). Each takes the bus cleanly from the
other; they just do not run at once.

See [responsible use](../responsible-use.md).
