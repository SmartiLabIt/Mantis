# ir - infrared remote control

Receives and replays infrared remote-control signals with a 3-pin 38 kHz demodulating IR receiver
(VS1838B-compatible) and a 940 nm emitter LED - learn a remote and play it back (TVs, air conditioners,
set-top boxes, and more). The IR parts are on the ESP32-S3's GPIOs (no SPI/I2C bus, so no contention).
Source:
[`src/tools/ir/`](../../src/tools/ir/) and the screen [`src/ui/screens/ir_screen.cpp`](../../src/ui/screens/ir_screen.cpp).

## Wiring

The full details are in the wiring map: [IR receiver](../hardware/wiring.md#ir-receiver) and
[IR transmitter](../hardware/wiring.md#ir-transmitter).

| Part | S3 | Note |
|------|----|------|
| Receiver VCC / GND (3 pins) | 3V3-S3 / GND | demodulating 38 kHz receiver (2.7–5.5 V) |
| Receiver OUT | GPIO 3 | demodulated signal (idle high, pulses low) |
| 940 nm LED via a 2N2222 transistor | GPIO 47 | LED off the 5V-S3 line (5 V → 47 Ω → LED → collector); GPIO 47 → 1 kΩ base, 10 kΩ pull-down; 38 kHz carrier, ~10 m range |

In the case the LED is glued in the left shoulder and the receiver in the right one, looking at the
screen ([case](../hardware/case.md)).

`CapInfrared` turns on from the board profile (there is no way to probe an IR part), so the tool and
screen appear as soon as the pins are set - point any remote at the receiver to check the wiring.

## Screen

**Infrared**, in **Modules → Infrared**. A header shows the receiver and emitter pins (`RX 3  TX 47`).
Below it a **status card** holds a live **activity** indicator (it lights when the receiver sees an IR
carrier - a quick way to confirm the wiring with any remote) and, kept on screen, the **loaded signal**
- its name and size - so you always know what **Send** will transmit; the last action's result appears
underneath it for a few seconds.

Five actions sit below the card, over a full-width **Universal power-off** button. Send, Save and Clear
act only once a signal is loaded:

- **Learn** - point a remote and press a button; it captures the signal as a raw mark/space timing
  list, so **any** remote works even when its protocol is unknown.
- **Send** - replay the loaded signal through the emitter LED, modulated at 38 kHz. The frame is sent
  five times, the way a remote repeats it on a key press, because many devices ignore a lone frame.
- **Save** - type a **name** on the on-screen keyboard (e.g. "TV power") and store the signal in
  **/mantis/ir** (each tool keeps its own folder) under that name; the name then stays shown as the
  loaded signal.
- **Load** - pick a saved signal from the library **by its name**; it becomes the loaded signal, ready
  for **Send**.
- **Clear** - drop the loaded signal, to learn or load another button.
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
| `ir send` | Replay the loaded signal (five frames) |
| `ir off` | Run the universal power-off sweep |
| `ir save <name>` | Save the current capture to `/mantis/ir` under a name |
| `ir mock` | Load a fake 12-edge signal, to test save/replay without a receiver |

Diagnostics (for the bench):

| Command | What it does |
|---------|--------------|
| `ir dump` | Print the raw mark/space list of the current capture |
| `ir sendf <hz>` | Replay at a chosen carrier (20000–60000 Hz), to find a device that is not 38 kHz |
| `ir loop` | Carrier self-test: replay while the on-board receiver watches - edges seen, with the emitter aimed at the receiver, mean the 38 kHz carrier is really present. It prints the frame sent and every edge received, in microseconds. In the case the receiver only sees the emitter by reflection, often too weakly to read the timing: aim the emitter at a white surface a few centimetres away |
| `ir hi` / `ir lo` | Hold the emitter steadily on / off (a phone camera shows 940 nm as a faint glow, to check the LED) |

## How it works

Learn records the receiver's edges as a raw microsecond mark/space list (it drops the idle lead-in and
stops on a 15 ms gap), so a signal is stored without knowing its protocol. Send drives the carrier with
the ESP32's **RMT** peripheral, not LEDC: RMT is the dedicated IR transmitter and emits the whole list
with a hardware-generated 38 kHz carrier (1/3 duty) on the marks, so a mid-frame task switch cannot
distort the timing, and it does not contend for the LEDC blocks the display backlight uses. A saved file
is a small text format - the carrier frequency and the raw list - read back and replayed by **Load**.

The receiver is a demodulating one: it takes the carrier off and gives only the marks and spaces, so the
carrier frequency of a remote cannot be measured from it, and Learn stores 38000. Measuring it would take
a non-demodulating sensor (an IR photodiode or phototransistor) on a GPIO of its own. Receivers tuned to a
nearby carrier (36 or 40 kHz) still take 38 kHz, with less range; `ir sendf` replays at another one.

## Notes

The emitter **transmits**, for your own equipment. The 2N2222 driver off 5 V gives roughly ten metres;
driving the LED straight from the GPIO would only reach about a metre. See
[responsible use](../responsible-use.md).
