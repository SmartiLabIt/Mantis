[Home](../../README.md) · [Documentation](../README.md)

# ESP32-S3 Nano N16R8

The reference board of Mantis: the **brain**. It drives the display, touch, SD card, GPS, BLE and the
wired-network tools, runs the user interface, and is the **master** of the UART link to the ESP32-C5
(see [the dual-radio architecture](../architecture-dual-radio.md)). With no C5 attached it also runs
the Wi-Fi tools on its own 2.4 GHz radio. Environment: `esp32s3_nano`. Profile:
[`src/hal/boards/esp32s3_nano.h`](../../src/hal/boards/esp32s3_nano.h).

## The board

| | |
|---|---|
| Chip | ESP32-S3R8: 2 Xtensa LX7 cores at 240 MHz, 512 KB of internal RAM |
| Flash | 16 MB, read on four lines (QIO) |
| PSRAM | 8 MB, octal, inside the chip |
| Radios | Wi-Fi 4 (802.11 b/g/n) at 2.4 GHz, Bluetooth LE 5 |
| USB | One USB-C connector, wired to the USB of the chip: console and upload |
| Antenna | PCB antenna and u.FL (IPEX) connector for an external antenna |
| Size | Arduino Nano format |

The same board is used by the EspWebMedia module of SmartiLab.

### External antenna

An external 2.4 GHz antenna on the u.FL connector extends the range of the scans. On many
boards the radio goes either to the PCB antenna or to the connector through a small 0 Ω
resistor or a solder jumper next to the connector: check yours before relying on the external
antenna. Never transmit (connect to Wi-Fi) with the connector selected and no antenna fitted.

## Pins

The headers carry 29 GPIO: 0 to 18, 21, 38 to 42, 45 to 48, plus `5V`, `3V3`, `GND`, `RST`.
The pin between 48 and 38 is GPIO 47 (the infrared TX): on the component side its pad reads `37`,
on the back `47`. The position of every pin on the two header rows, and its use, is in the
[wiring map](../hardware/wiring.md#board-headers).

| GPIO | Use in Mantis |
|------|---------------|
| 0 | BOOT button. Read at power-on: keep it free or use it as an input with care. Joystick OK, module pin MID (held at power-on = download mode) |
| 1 | Battery voltage, through a divider of two 100 kΩ resistors from the cells, before the switch, with a 100 nF filter ([battery](../hardware/battery.md)) |
| 2, 4 | Inter-board **UART2 link to the ESP32-C5**: TX 4 → C5 RX, RX 2 ← C5 TX, 115200, 1 kΩ in series on each line, common GND, S3 master. These were the W5500's CS/INT pins; the W5500 is now on the C5 |
| 8 | GPS **TX** → module RX (UART1): lets the S3 send power-save commands to the GPS (ex-W5500 RST) |
| 9 | **C5 reset/wake** → C5 `EN` through 330 Ω: the S3 restarts the C5 (C5 first) and wakes it from deep sleep |
| 3 | **Infrared RX**: a 3-pin 38 kHz IR receiver OUT (idle high, pulses low). Strapping pin, input only after boot. See [ir](../tools/ir.md) |
| 47 | **Infrared TX**: 940 nm LED via a 2N2222 transistor off 5 V (GPIO → 1 kΩ base, 10 kΩ pull-down; 5 V → 47 Ω → LED → collector), 38 kHz carrier. Plain output, not strapping |
| 45 | PN532 **NFC RST** (RSTPDN): pulsed at boot to hard-reset the reader, so emulation never leaves it stuck. Strapping pin, driven only after boot. See [nfc](../tools/nfc.md) |
| 5, 6, 7, 17 | SD card: MISO, MOSI, SCK, CS (secondary SPI bus, the SD card alone on it) |
| 10, 14, 21, 48 | Display: CS, DC, RESET, backlight. GPIO 48 also drives one of the two LEDs of the board (marked `G48`): it glows with the backlight |
| 11, 12, 13 | SPI bus of display and touch: MOSI, SCK, MISO (touch `T_DO`, and the display `SDO` if wired) |
| 15 | Touch CS. The touch IRQ is not wired: the touch is read over SPI |
| 16 | 5-way joystick RIGHT, module pin UP |
| 18 | GPS **RX** ← module TX (UART1): NMEA from the GPS, 9600 baud |
| 19, 20 | USB of the chip, the console. **Reserved**, not on the headers |
| 26 to 32 | Flash. **Reserved**, not on the headers |
| 33 to 37 | Octal PSRAM. **Reserved** |
| 38, 39, 46 | 5-way joystick UP, DOWN, LEFT: module pins LET, RHT, DWN, because the module is mounted rotated (check the GPIO 46 pad on the back). OK (module pin MID) is on GPIO 0, RIGHT (module pin UP) on GPIO 16 |
| 40 | PN532 **NFC IRQ**: the reader pulls it low when a result is ready (its data is on the I2C bus below) |
| 41, 42 | I2C SDA, SCL: DS3231 real-time clock ([wiring](../hardware/rtc-ds3231.md)) and its EEPROM, and the **PN532 NFC** reader (0x24). See [nfc](../tools/nfc.md) |

GPIO 11, 12, 13 are the native pins of the first SPI controller: the display runs at 40 MHz
through them. ADC1 (GPIO 1 to 10) is the only analog converter usable while the Wi-Fi is on, so
analog inputs stay on those pins.

The console command `board` prints the capabilities and the reserved pins of the running
profile. Wiring of the display: [hardware/display-2.8-spi.md](../hardware/display-2.8-spi.md).

### External antenna and reception

The board has a ceramic antenna (the red part marked `C3`) and an IPEX (u.FL) connector, with no
antenna switch between them. On the reference board the connector is **in parallel** with the
ceramic antenna: an external antenna adds to it, it does not replace it. Measured with Mantis,
six passive passes of 300 ms per channel each time, mean signal in dBm:

| Access point | With the external antenna | Without | With it again |
|--------------|---------------------------|---------|---------------|
| Weak one, another room | -79.7 | -89.7 | -81.3 |
| Strong one | -71.0 | -73.2 | -74.5 |

The external antenna adds 8 to 10 dB on the weak access point, more than doubling the range at
the same signal; on the strong one the difference stays within the 2-3 dB the readings vary
anyway. Keep the antenna upright, away from the wires of the display.

To check an antenna, compare a few passes with and without it:

```
mantis> wifi dwell 300
mantis> wifi clear
mantis> wifi scan
```

Boards of the same kind may route the radio differently, with a 0 Ω resistor that selects one
antenna or the other: if removing the external antenna changes nothing at all on every network,
the connector is not used. Giving the whole signal to the external antenna means removing a part
of the antenna network with a soldering iron: not needed for Mantis.

### Transmit power

On this board the firmware caps the Wi-Fi transmit power at 17 dBm (`wifi.maxTxPower = 68` in the
profile). At the chip default of 20 dBm the wired unit received normally but put almost nothing on
the air: the access point of the Web Browser reported "up" and no phone or PC saw it. Measured on
2026-12-22 with a bare access-point sketch, the ESP32-C5 next to it as the receiver:

| Transmit power | Access point on the air |
|----------------|-------------------------|
| 19.5 dBm | about 30 % of the time, in short bursts |
| 17 dBm and below | 100 %, also with the backlight, the PN532 and the buses on |

Why the top step fails on this unit (the 3.3 V rail sagging on the transmit peaks, or the antenna
detuned by the parts around it) has not been measured. The cap costs 3 dB of range and applies to
every Wi-Fi tool of the S3; the ESP32-C5 keeps its full power.

## Build and flash

```sh
pio run -e esp32s3_nano -t upload
pio device monitor
```

The PSRAM is octal: the environment sets `board_build.arduino.memory_type = qio_opi`. A firmware
built for a quad PSRAM does not find it.

After an upload the board may stay in download mode and print nothing: press RESET, or unplug
and plug the cable. See [building.md](../building.md#if-the-upload-does-not-start-or-the-board-looks-dead-after-it).

## Check

At the prompt, `info` must show `ESP32-S3`, 16 MB of flash and about 8 MB of PSRAM; `board`
must list PSRAM among the capabilities. If PSRAM is missing, the board is not an N16R8 or the
environment is not `esp32s3_nano`.
