# ESP32-S3 Nano N16R8

The reference board of Mantis. Environment: `esp32s3_nano`. Profile:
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
The pin between 48 and 38 is printed `47` on the front and looks like `37` on the back: Mantis
does not use it until it is checked.

| GPIO | Use in Mantis |
|------|---------------|
| 0 | BOOT button. Read at power-on: keep it free or use it as an input with care |
| 1 | Battery voltage (planned) |
| 2, 4, 8, 9 | Free, analog inputs (ADC1) |
| 3, 45, 46 | Read at power-on (strapping): usable, but nothing that pulls them at start-up |
| 5, 6, 7, 17 | SD card: MISO, MOSI, SCK, CS (secondary SPI bus) |
| 10, 14, 21, 48 | Display: CS, DC, RESET, backlight |
| 11, 12, 13 | SPI bus of display and touch: MOSI, SCK, MISO |
| 15, 16 | Touch: CS, IRQ |
| 18 | Free |
| 19, 20 | USB of the chip, the console. **Reserved**, not on the headers |
| 26 to 32 | Flash. **Reserved**, not on the headers |
| 33 to 37 | Octal PSRAM. **Reserved** |
| 38, 39, 40 | Push buttons UP, DOWN, OK (optional, planned) |
| 41, 42 | I2C SDA, SCL: real-time clock, EEPROM (planned) |

GPIO 11, 12, 13 are the native pins of the first SPI controller: the display runs at 40 MHz
through them. ADC1 (GPIO 1 to 10) is the only analog converter usable while the Wi-Fi is on, so
analog inputs stay on those pins.

The console command `board` prints the capabilities and the reserved pins of the running
profile. Wiring of the display: [hardware/display-2.8-spi.md](../hardware/display-2.8-spi.md).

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
