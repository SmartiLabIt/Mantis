[Home](../../README.md) · [Documentation](../README.md)

# Battery and battery level

The reference build runs on a V8 battery shield for two 18650 Li-ion cells in parallel, with
protection, a 5 V boost and a charging socket; its 3 V outputs are not used. Two resistors let
Mantis measure the cells and show the level in the status bar. Software: [power](../tools/power.md).

> [!WARNING]
> Check the polarity of both cells against the marks of the shield before fitting them, and bring the two
> cells to the same charge first: they are in parallel.

## Measuring the level: the divider

A Li-ion cell goes up to 4.2 V, more than an ESP32 pin can take (3.3 V). Two equal resistors in
series halve it: at most 2.1 V reaches the pin.

```
 + of the cells ──[ 100 kΩ ]──┬──[ 100 kΩ ]── GND
                              │
                           GPIO 1
```

| From | To |
|------|----|
| `+` of the cells (the battery holder) | first 100 kΩ resistor |
| junction of the two resistors | GPIO 1 |
| second 100 kΩ resistor | GND |
| GND of the battery shield | GND of the ESP32-S3 Nano |

- Take the `+` **directly from the cells** (BAT+), not from the 5 V or 3 V outputs of the shield: those are regulated and always read the same.
- The grounds of the shield and of the board must be connected, or the reading is meaningless.
- The divider draws about 20 µA: years to drain the cells.
- GPIO 1 is on the first analog converter (ADC1), the one that works while the Wi-Fi is on.

- A 100 nF ceramic capacitor between GPIO 1 and GND, close to the board, steadies the reading:
  with 100 kΩ resistors the analog input of the ESP32 reads better from a capacitor.

Then `battery` in the console shows the voltage, the level and the voltage at the pin.

### Two cells in series

Two cells in series (2S) reach **8.4 V**: two equal resistors would put 4.2 V on the pin, more
than the ESP32 can take, and damage it. Use a divider of 1 to 4, for example **300 kΩ above and
100 kΩ below** (2.1 V on the pin at 8.4 V), and tell the board profile:

```cpp
{1, 4.0f, 2},   // battery: GPIO 1, divider x4, 2 cells in series
```

The level is then computed per cell. A 2S pack also needs a 2S protection and balancing board
(BMS) and a step-down converter to 5 V for the board: the `5V` pin does not take 8 V.

## Powering the boards from the shield

The 5 V output of the shield goes through one SS34 diode per board: D1 to the S3 `5V` pin and its 5V-S3
line (display, GPS, IR LED), D2 to the C5 `5V` pin. The ON/OFF button is not on this line: it is a
momentary push button in parallel with K1, the key of the shield, which turns the output on and off
([ON/OFF button](wiring.md#onoff-button)).
The diodes stop a USB cable plugged into one board from powering the other board, the shield or the
PC, so the boards can stay on the shield while a USB cable is connected. Each board makes its own
3.3 V, and the two 3.3 V rails are never joined.

The full power path, the shield settings and what happens with a USB cable plugged in are in the
[wiring map](wiring.md#power).

## Troubleshooting

| Symptom | Likely cause |
|---------|--------------|
| Status bar `--`, `battery`: *not found: 0.1 V measured* | Divider not wired, or the shield's GND not connected to the board's |
| `battery`: *not found: 5.0 V measured* | `+` taken from the 5 V output instead of the cells |
| Level stuck near 0 % with full cells | `+` taken from the 3 V output instead of the cells |
| The button does nothing | Wires not on the two contacts of K1, or a shield that waits for the charger after the cells were fitted: connect it once |
| Mantis turns itself off after a few seconds | HOLD / NORMAL selector of the shield on NORMAL |
| Level jumps while charging | Normal: the voltage of a cell being charged is higher than at rest |
| The voltage wanders by tenths of a volt | A loose contact in the divider, or no capacitor on GPIO 1: `battery test` |
| `battery test`: *resistors of a few kOhm or less* | 100 Ω instead of 100 kΩ: brown-black-**brown** is 100 Ω, brown-black-**yellow** 100 kΩ |
