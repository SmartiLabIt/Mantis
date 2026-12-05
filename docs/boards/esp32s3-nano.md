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

| GPIO | Use in Mantis |
|------|---------------|
| 0 | BOOT button. Read at power-on: keep it free or use it as an input with care |
| 3, 45, 46 | Read at power-on (strapping): usable, but nothing that pulls them at start-up |
| 19, 20 | USB of the chip, the console. **Reserved** |
| 26 to 32 | Flash. **Reserved** |
| 33 to 37 | Octal PSRAM. **Reserved** |
| 1 to 10 | Analog inputs (ADC1): battery voltage, analog sensors |
| Others | Free for the display, SD card, buttons, I2C, nRF24L01+: assigned in the next steps |

The console command `board` prints the reserved pins of the running profile.

The wiring of the display, touch, SD card, buttons, battery and I2C bus is added to this page,
and to the profile, as each part is tested.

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
