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
| 940 nm LED via a 2N2222 transistor | GPIO 46 | LED off 5 V (5 V → 47 Ω → LED → collector); GPIO 46 → 1 kΩ base, 10 kΩ pull-down; 38 kHz carrier, ~10 m range |

`CapInfrared` turns on from the board profile (there is no way to probe an IR part), so the tool and
screen appear as soon as the pins are set - point any remote at the receiver to check the wiring.

## Screen

**Infrared**, in **Modules → Infrared**: the receiver/emitter pins, a live **activity** indicator (it
lights when the receiver sees an IR carrier - a quick way to confirm the wiring with any remote), a
full-width **Universal power-off** button, and a row of four actions:

- **Learn** - point a remote and press a button; it captures the signal as a raw mark/space timing
  list, so **any** remote works even when its protocol is unknown.
- **Send** - replay the captured (or loaded) signal through the emitter LED, modulated at 38 kHz.
- **Save** - type a **name** on the on-screen keyboard (e.g. "TV power") and store the signal in
  **/mantis/ir** (each tool keeps its own folder) under that name.
- **Load** - pick a saved signal from the library **by its name** and replay it.
- **Universal power-off** - sweep a built-in table of common TV power codes (a "TV-B-Gone"), so TVs in
  range switch off. The screen shows the progress (codes sent / total). It covers Samsung, LG, Sony and
  Philips today (NEC, Samsung, Sony SIRC and RC5 protocols); the table is easy to extend.

## Still to come

- Protocol decode (NEC, RC5/RC6, Sony, Samsung, …) to name a captured signal.
- More brands in the power-off table.

## Command `ir`

| Command | What it does |
|---------|--------------|
| `ir` | Show the pins, whether a signal is present, the marks seen, and the last capture size |
| `ir learn` | Capture one remote button (4 s) |
| `ir send` | Replay the last captured signal |
| `ir off` | Run the universal power-off sweep |

## Notes

The emitter **transmits**, for your own equipment. The 2N2222 driver off 5 V gives roughly ten metres;
driving the LED straight from the GPIO would only reach about a metre. See
[responsible use](../responsible-use.md).
