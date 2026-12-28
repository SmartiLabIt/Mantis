[Home](../../README.md) · [Documentation](../README.md)

# sysinfo - System information

Shows what the device is made of and how it is doing: chip, memory, radios, board profile. The
[Diagnostics screen](#diagnostics-screen) checks that each module answers. Runs on every board. Source:
[`src/tools/sysinfo/sysinfo.cpp`](../../src/tools/sysinfo/sysinfo.cpp), the screen
[`src/ui/screens/diagnostics_screen.cpp`](../../src/ui/screens/diagnostics_screen.cpp).

## Commands

### `info`

Chip, memory, radios, uptime and firmware.

| Line | Meaning |
|------|---------|
| Board | Name and id of the board profile |
| Chip | Model, silicon revision, cores, clock |
| Flash | Size of the flash memory |
| PSRAM | External RAM and how much is free; `none` if the board has none or it was not found |
| Heap | Free internal RAM now, and the lowest it has been since start: if the lowest gets close to zero, something uses too much memory |
| MAC | Wi-Fi address of the device |
| Radios | Wi-Fi bands and Bluetooth of this chip |
| Reset | Why the device last started: power on, software restart, crash, watchdog, brownout... |
| Uptime | Time since start: days, hours, minutes, seconds |
| Time | Local date and time, or *time not set* (see [clock](clock.md)) |
| Battery | Voltage and level, on boards with a battery input (see [power](power.md)) |
| Framework | ESP-IDF and Arduino core versions |
| Firmware | Mantis version, git commit and build date |

A reset caused by *crash*, *watchdog* or *brownout* is worth a look: brownout means the supply
voltage dropped, often a weak USB cable or a low battery.

### `board`

The board profile: its capabilities and the pins that must not be wired (flash, PSRAM, USB).
Use it before wiring a new part.

## Diagnostics screen

System → Diagnostics checks the modules of both boards, each by asking the part itself, with a tab for
the S3 and one for the C5. A part the board profile has is always listed, so one that is not fitted or
stops answering reads DOWN. The S3 checks repeat every second; the C5 tab asks the C5 every 2 s and shows
only a report that arrived since the tab was opened, otherwise "C5 not responding".

<img src="../images/ui-diagnostics-s3.png" alt="Diagnostics, S3 tab: display, touch, SD card, I2C bus, NFC, infrared, GPS, Wi-Fi, BLE and link to the C5, all UP" width="240"> <img src="../images/ui-diagnostics-c5.png" alt="Diagnostics, C5 tab: Wi-Fi, nRF24, Sub-GHz, LoRa and Ethernet, all UP" width="240">

Three parts have no row; the console checks them: the joystick (`joy`), the DS3231 clock (`i2c`, address
0x68) and the battery (`battery`).

| Row | Board | Check |
|-----|-------|-------|
| Display | S3 | The panel started |
| Touch | S3 | The XPT2046 answers: its temperature input reads mid-scale. A missing chip or a broken T_DO or T_CS line reads all zeros or all ones |
| SD card | S3 | The card's first sector reads. No card, or one pulled out after the mount, reads DOWN |
| I2C bus | S3 | SDA and SCL idle high. A missing pull-up, a short or a device holding a line low reads DOWN |
| NFC | S3 | The PN532 answers at its I2C address, 0x24 |
| Infrared | S3 | A receiver is on the RX pin: the line, pulled low for a few microseconds and released, comes back high through the receiver's own pull-up; a bare pin stays low. The emitter LED cannot be checked: nothing comes back from it |
| GPS | S3 | Valid NMEA sentences in the last two seconds |
| Wi-Fi | S3, C5 | The Wi-Fi driver starts. If no tool has it on, it is started and stopped again |
| BLE | S3 | The Bluetooth controller starts. If no Bluetooth tool has it up, it is started and stopped again |
| Link to C5 | S3 | A frame came from the C5 in the last three seconds (it answers a ping every second) |
| nRF24 | C5 | A register written and read back (RF_CH) |
| Sub-GHz | C5 | The CC1101's VERSION register reads a real value (not 0x00 or 0xFF) |
| LoRa | C5 | The SX1262's sync-word register written and read back |
| Ethernet | C5 | The W5500's VERSIONR register reads 0x04. The chip is let out of reset for the read and goes back after, since its clock disturbs the GPS. UP while the wired link is up |

The Wi-Fi and BLE rows show "..." for a moment while their check runs. The C5 runs its checks at most
every 8 s. The nRF24, CC1101, SX1262 and W5500 share one SPI bus on the C5: while a tool or the wired link
holds it, those rows keep their last result. Bluetooth is not checked on the C5: on Mantis it runs on the
S3.
