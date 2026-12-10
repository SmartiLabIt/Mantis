# Mantis documentation

| Page | What it covers |
|------|----------------|
| [Architecture](architecture.md) | How the firmware is organised: layers, start-up, tools, console |
| [Dual-radio architecture](architecture-dual-radio.md) | The two-board device (ESP32-S3 brain + ESP32-C5 Wi-Fi radio) and the UART link |
| [Hardware abstraction layer](hal.md) | Board profiles, capabilities, reserved pins, adding a board |
| [Building and flashing](building.md) | PlatformIO set-up, environments, upload, monitor, tests, versions |
| [Serial console](cli.md) | Using the console and every built-in command |
| [User interface](ui.md) | Display, menu, status bar, screenshots, brand font |
| [Responsible use](responsible-use.md) | What Mantis does and does not do, and the law |
| [Roadmap](roadmap.md) | The tools done, being built, and planned |

## Boards

| Board | Guide |
|-------|-------|
| ESP32-S3 Nano N16R8 (reference) | [boards/esp32s3-nano.md](boards/esp32s3-nano.md) |
| ESP32-C5 mini boards | [boards/esp32c5.md](boards/esp32c5.md) |

## Hardware modules

The external parts Mantis supports or will support, how to wire them and what they are for:
[hardware/README.md](hardware/README.md). Wiring of the reference build:

| Part | Guide |
|------|-------|
| 2.8" SPI display with touch and SD slot | [hardware/display-2.8-spi.md](hardware/display-2.8-spi.md) |
| DS3231 real-time clock | [hardware/rtc-ds3231.md](hardware/rtc-ds3231.md) |
| Battery and battery level | [hardware/battery.md](hardware/battery.md) |

## Tools

One page per tool, with its commands and an example of what it prints:
[tools/README.md](tools/README.md).
