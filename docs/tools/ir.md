# ir - infrared remote control

Receives and replays infrared remote-control signals with a 3-pin 38 kHz demodulating IR receiver
(VS1838B-compatible) and a 940 nm emitter LED - learn a remote and play it back (TVs, air conditioners,
set-top boxes, and more). The IR parts are on the ESP32-S3's GPIOs (no SPI/I2C bus, so no contention).
Source:
[`src/tools/ir/`](../../src/tools/ir/) and the screen [`src/ui/screens/ir_screen.cpp`](../../src/ui/screens/ir_screen.cpp).

## Wiring

See the [wiring map](../hardware/wiring.md#infrared-38-khz-ir-receiver--940-nm-led) for the full details.

| Part | S3 | Note |
|------|----|------|
| Receiver VCC / GND (3 pins) | 3.3 V / GND | demodulating 38 kHz receiver (2.7–5.5 V) |
| Receiver OUT | GPIO 3 | demodulated signal (idle high, pulses low) |
| 940 nm LED (+) through 100 Ω | GPIO 46 | resistor required (≥ 82 Ω); 38 kHz carrier; a transistor adds range |

`CapInfrared` turns on from the board profile (there is no way to probe an IR part), so the tool and
screen appear as soon as the pins are set - point any remote at the receiver to check the wiring.

## Screen

**Infrared**, in **Modules → Infrared**: the receiver/emitter pins and a live **activity** indicator
(it lights when the receiver sees an IR carrier - a quick way to confirm the wiring with any remote),
with four actions:

- **Learn** - point a remote and press a button; it captures the signal as a raw mark/space timing
  list, so **any** remote works even when its protocol is unknown.
- **Send** - replay the captured (or loaded) signal through the emitter LED, modulated at 38 kHz.
- **Save** - type a **name** on the on-screen keyboard (e.g. "TV power") and store the signal in
  **/mantis/ir** (each tool keeps its own folder) under that name.
- **Load** - pick a saved signal from the library **by its name** and replay it.

## Still to come

- **Universal power-off** - sweep the power codes of many TV brands to turn off any TV (a "TV-B-Gone").
- Protocol decode (NEC, RC5/RC6, Sony, Samsung, …) to name a captured signal.

## Command `ir`

| Command | What it does |
|---------|--------------|
| `ir` | Show the pins, whether a signal is present, the marks seen, and the last capture size |
| `ir learn` | Capture one remote button (4 s) |
| `ir send` | Replay the last captured signal |

## Notes

The emitter **transmits**, for your own equipment. Direct-drive from the GPIO is short range; a
transistor on the LED adds range. See [responsible use](../responsible-use.md).
