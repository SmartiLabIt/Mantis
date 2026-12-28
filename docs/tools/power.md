[Home](../../README.md) · [Documentation](../README.md)

# power - Battery

Measures the battery and shows its level in the status bar. Needs a board profile with a battery
input (capability `battery`); wiring in [hardware/battery.md](../hardware/battery.md). Source:
[`src/drivers/battery.cpp`](../../src/drivers/battery.cpp),
[`src/tools/power/power.cpp`](../../src/tools/power/power.cpp).

## How the level is measured

Two equal resistors halve the voltage of the cell, so that the ESP32 can read it on an analog
pin. Once a second Mantis takes 24 readings, leaves out the 4 highest and the 4 lowest (the analog
input is noisier while the radio works), averages the rest, multiplies by two, and smooths the
result over about ten seconds. The level shown moves by 3 points or more, so that it does not
flicker. The level comes from the voltage of a Li-ion cell at rest:

| Voltage | 4.20 | 4.10 | 4.00 | 3.92 | 3.85 | 3.80 | 3.75 | 3.70 | 3.65 | 3.55 | 3.40 | 3.20 |
|---------|------|------|------|------|------|------|------|------|------|------|------|------|
| Level % | 100 | 90 | 80 | 70 | 60 | 50 | 40 | 30 | 20 | 10 | 5 | 0 |

It is an estimate: while charging the voltage is higher than at rest, under load lower, and
cells differ. A reading below 2.5 V or above 4.5 V means no cell, or a divider not wired: the
status bar then shows `--`.

With several cells in series (`cells` in the board profile, see
[hardware/battery.md](../hardware/battery.md#two-cells-in-series)) the level comes from the
voltage of each cell.

## Command `battery`

| Command | What it does |
|---------|--------------|
| `battery` | Voltage of the battery, level, voltage at the pin, divider and cells of the board profile |
| `battery test` | Checks the wiring of the divider, without a multimeter |

On the reference build, battery shield with two 18650 cells in parallel, two 100 kΩ resistors and
a 100 nF capacitor:

```
mantis> battery
  Voltage    3.90 V
  Level      66% (estimated from the voltage)
  Input      GPIO 1 at 1.95 V, divider x2.0, 1 cell in series
mantis> battery test
  GPIO 1 after a pull down  1948 mV
  GPIO 1 after a pull up    1949 mV
  GPIO 1 with the pull-up   2809 mV, after 1.5 s 2805 mV
  -> The divider answers: battery 3.90 V.
  -> Divider resistors: tens of kOhm or more each, as advised: fine.
```

### `battery test`

The ESP32 has small resistors inside (about 45 kΩ) that can pull a pin up or down. The test pulls
GPIO 1 down, then up, lets it go each time and reads where it settles, then reads it with the
pull-up on, for 60 ms and for 1.5 s. How the voltage moves tells:

| Result | Meaning |
|--------|---------|
| *tied to GND* | A wire, the capacitor or a resistor shorts GPIO 1 to ground |
| *not connected to the divider* | It settles where it was left: the wire to GPIO 1 has no contact |
| *the + of the cells does not reach the upper resistor* | It settles at 0 V |
| *too high* | The lower resistor is missing, or the cells are in series (see the board profile) |
| *the voltage keeps rising* | The capacitor on GPIO 1 is much larger than 100 nF |
| *the divider answers: battery 3.90 V* | Wired correctly |

After a correct reading the test also tells the class of the resistors from how far the pull-up
moves the pin: two 100 kΩ resistors move it by several hundred millivolts (860 mV above),
resistors of a few kΩ or less hardly at all. Only a class, not a value: the internal pull-up
varies a lot from chip to chip. Low resistors measure correctly but drain the cells all the time,
even with Mantis off: two 100 Ω resistors by mistake draw about 20 mA.

## Status bar

The battery icon fills with the level, green; orange below 30 %, red below 15 %. The number is the
level in per cent.
