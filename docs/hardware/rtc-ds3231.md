[Home](../../README.md) · [Documentation](../README.md)

# DS3231 real-time clock

Keeps the date and time while Mantis is off, from a coin cell on the module, so that the files
the tools save carry the right time without a network. The DS3231 is temperature compensated:
it drifts by about a minute a year. Software: [clock](../tools/clock.md).

The reference build uses the common blue DS3231 module (often marked ZS-042) with six pins,
`GND`, `VCC`, `SDA`, `SCL`, `SQW`, `32K`, and a CR2032 holder. It also carries a small AT24C32
EEPROM, which Mantis does not use. The small "DS3231 mini" modules for the Raspberry Pi (pins
`+`, `D`, `C`, `NC`, `-`) work the same way.

A DS1302 module (pins `RST`, `DAT`, `CLK`) is a different clock: three dedicated wires instead of
the I2C bus, no temperature compensation (seconds a day of drift), not supported.

## Wiring to the ESP32-S3 Nano

| Module pin | ESP32-S3 Nano | Note |
|------------|---------------|------|
| `VCC` (or `+`) | `3V3` | **Not 5 V**: the I2C lines would be pulled to 5 V, and see the coin cell below |
| `GND` (or `-`) | `GND` | |
| `SDA` (or `D`) | GPIO 41 | I2C data |
| `SCL` (or `C`) | GPIO 42 | I2C clock |
| `SQW`, `32K`, `NC` | - | Not connected |

The module has its own pull-up resistors on SDA and SCL. Other I2C modules can share the two
wires: each has its own address (see [i2c](../tools/i2c.md)). `i2c` lists the clock at `0x68`
and, on the blue module, its EEPROM at `0x57`.

The `POWER` LED of the blue module draws 1-2 mA all the time: worth removing on a device that
runs on battery.

## First start

1. Wire with the board unplugged, then connect the USB cable.
2. `i2c` must list `0x68  DS3231 real-time clock`.
3. `time` shows `RTC  DS3231, time lost (set it)` the first time: the clock has never been set.
4. Set it: `python tools/settime.py COM9`, or `time set 2026-12-05 21:30`.
5. Restart (`reboot`): the log shows `clock: <date and time> from the real-time clock`.

At start Mantis also makes sure that the oscillator keeps running on the coin cell.

## Coin cell

The clock keeps time on the coin cell when the board is off. If `time` says *time lost* after
the board was off, the cell is flat or missing.

The blue module has a charging circuit for a rechargeable cell (LIR2032): a diode and a 200 Ω
resistor between `VCC` and the cell. With an ordinary CR2032, which must not be charged, power the
module at **3.3 V**: the diode then leaves almost nothing to charge with. At 5 V it would charge
the CR2032; if the module must run at 5 V, remove that resistor or use a LIR2032.

## Troubleshooting

| Symptom | Likely cause |
|---------|--------------|
| `i2c`: no device answers | SDA and SCL swapped, or no 3.3 V / GND on the module |
| `time`: *time lost (set it)* at every start | Coin cell flat or missing |
| The time is off by whole hours | Time zone: `time zone ...`, see [clock](../tools/clock.md#time-zones) |
