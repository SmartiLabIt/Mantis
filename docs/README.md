[Home](../README.md)

# Mantis documentation

**Want to build one? Start from [Build your own](build-your-own.md)**: the parts, the prints, the firmware,
the wiring, the assembly and the final check, in order.

**Want to use one? Read the [User Manual](manual/README.md)** (or [download the PDF](https://github.com/SmartiLabIt/Mantis/raw/main/docs/manual/Mantis-User-Manual.pdf)): every tool explained — what it
does, the concept behind it, how to drive it from the screen and the console, and what to do with the
files on a PC.

| Page | What it covers |
|------|----------------|
| [**User Manual**](manual/README.md) · [PDF](https://github.com/SmartiLabIt/Mantis/raw/main/docs/manual/Mantis-User-Manual.pdf) | How to use every tool: what it does, the concept behind it, the screen and console, and the files on the PC — online, or the whole manual as a downloadable PDF |
| [Build your own](build-your-own.md) | The complete list of the parts and every step, from the print to the final check |
| [Where to buy the parts](hardware/README.md#hardware-used-in-the-reference-build) | The shop page each part of the reference build was bought from |
| [Install from the browser](install.md) | The Web Flasher: the first firmware of both boards, and any later version without internet |
| [Architecture](architecture.md) | How the firmware is organised: layers, start-up, tools, console |
| [Dual-radio architecture](architecture-dual-radio.md) | The two-board device (ESP32-S3 brain + ESP32-C5 Wi-Fi radio) and the UART link |
| [Hardware abstraction layer](hal.md) | Board profiles, capabilities, reserved pins, adding a board |
| [Building and flashing](building.md) | PlatformIO set-up, environments, upload, monitor, tests, versions |
| [Serial console](cli.md) | Using the console and every built-in command |
| [User interface](ui.md) | Display, menu, status bar, screenshots, brand font |
| [Responsible use](responsible-use.md) | What Mantis does and does not do, and the law |

## Boards

| Board | Guide |
|-------|-------|
| ESP32-S3 Nano N16R8 (reference) | [boards/esp32s3-nano.md](boards/esp32s3-nano.md) |
| ESP32-C5 (Waveshare ESP32-C5-WIFI6-KIT on the reference build) | [boards/esp32c5.md](boards/esp32c5.md) |

## Hardware modules

The external parts Mantis supports or will support, how to wire them and what they are for:
[hardware/README.md](hardware/README.md). Wiring of the reference build:

| Part | Guide |
|------|-------|
| 2.8" SPI display with touch and SD slot | [hardware/display-2.8-spi.md](hardware/display-2.8-spi.md) |
| DS3231 real-time clock | [hardware/rtc-ds3231.md](hardware/rtc-ds3231.md) |
| Battery and battery level | [hardware/battery.md](hardware/battery.md) |
| PN532 NFC reader (13.56 MHz, I2C) | [tools/nfc.md](tools/nfc.md#wiring) |
| nRF24L01+ (2.4 GHz, SPI, on the C5) | [tools/nrf24.md](tools/nrf24.md) |
| CC1101 sub-GHz (433 MHz, SPI, on the C5) | [tools/subghz.md](tools/subghz.md) |
| SX1262 LoRa (868 MHz, SPI, on the C5) | [tools/lora.md](tools/lora.md) |
| IR receiver + 940 nm LED (38 kHz, on the S3) | [tools/ir.md](tools/ir.md#wiring) |
| GPS NEO-6M (UART) | [tools/gps.md](tools/gps.md) |

| Build | Guide |
|-------|-------|
| Complete wiring of both boards: full diagram, power path, every module pin by pin, header maps | [hardware/wiring.md](hardware/wiring.md) |
| Case 3D: the 3D-printed enclosure, how to print and assemble it | [hardware/case.md](hardware/case.md) |

## Tools

One page per tool, with its commands and an example of what it prints:
[tools/README.md](tools/README.md). Three of them serve the device itself: the
[Diagnostics screen](tools/sysinfo.md#diagnostics-screen), which checks that every module answers, the
[updates over the air](tools/update.md) and the [SD card over Wi-Fi](tools/webshare.md).
