# ir - infrared remote control

Receives and replays infrared remote-control signals with a 38 kHz receiver (VS1838B) and a 940 nm
emitter LED - learn a remote and play it back (TVs, air conditioners, set-top boxes, and more). The IR
parts are on the ESP32-S3's GPIOs (no SPI/I2C bus, so no contention). Source:
[`src/tools/ir/`](../../src/tools/ir/) and the screen [`src/ui/screens/ir_screen.cpp`](../../src/ui/screens/ir_screen.cpp).

## Wiring

See the [wiring map](../hardware/wiring.md#infrared-vs1838b-receiver--940-nm-led) for the full details.

| Part | S3 | Note |
|------|----|------|
| VS1838B VCC / GND | 3.3 V / GND | |
| VS1838B OUT | GPIO 3 | demodulated signal (idle high, pulses low) |
| 940 nm LED (+ ~100 Ω) | GPIO 46 | 38 kHz carrier; a transistor adds range |

`CapInfrared` turns on from the board profile (there is no way to probe an IR part), so the tool and
screen appear as soon as the pins are set - point any remote at the receiver to check the wiring.

## Screen

**Infrared**, in **Modules → Infrared**: the receiver/emitter pins, a live **activity** indicator (it
lights when the receiver sees an IR carrier - a quick way to confirm the wiring with any remote), and
the count of marks seen. The capture, replay, library and universal actions land here as they are
built (see below).

## Planned features

Built incrementally, like the NFC module:

- **Learn** - capture a remote button: decode the common protocols (NEC, RC5/RC6, Sony SIRC, Samsung,
  Panasonic, …) and keep the **raw timings** too, so any remote works even when its protocol is unknown.
- **Replay / Transmit** - send a captured or saved signal through the emitter LED.
- **Save to SD** - store captured signals in **/mantis/ir** (each tool keeps its own folder), as a
  library of remotes and buttons.
- **Library** - browse the saved signals on the device and transmit one.
- **Universal power-off** - sweep the power codes of many TV brands to turn off any TV (a "TV-B-Gone").
- **Record a whole remote** - capture several buttons into one named set.

## Command `ir`

| Command | What it does |
|---------|--------------|
| `ir` | Show the receiver/emitter pins, whether a signal is present, and the marks seen |

## Notes

The emitter **transmits**, for your own equipment. Direct-drive from the GPIO is short range; a
transistor on the LED adds range. See [responsible use](../responsible-use.md).
