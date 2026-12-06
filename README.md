<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/brand/banner-dark.svg">
    <img src="assets/brand/banner-light.svg" alt="Mantis by SmartiLab" width="340">
  </picture>
</p>

<p align="center">
  An open-source Wi-Fi, Bluetooth and wired-network security tool for ESP32 boards.<br>
  It scans and monitors Wi-Fi (2.4 and 5 GHz) and Bluetooth, captures traffic to PCAP for
  Wireshark, runs authorized deauthentication and WPA-handshake tests, tracks devices and BLE
  tags, detects common attacks, runs a honeypot, maps networks by GPS, connects to wired
  networks over Ethernet, and reads RFID and NFC tags.
</p>

<p align="center">
  <a href="LICENSE">GPL-3.0</a> ·
  <a href="docs/README.md">Documentation</a> ·
  <a href="docs/responsible-use.md">Responsible use</a> ·
  <a href="https://smartilab.it">SmartiLab</a>
</p>

---

> **Status: early development.** The core is in place: hardware abstraction layer, board
> profiles, serial console, colour touch display, SD card, clock and battery, and the radio
> tools: Wi-Fi and Bluetooth scanners, packet monitor with attack detection and capture. More
> arrive step by step, each one tested on real hardware before it is published.
> See [CHANGES.md](CHANGES.md).

## What Mantis is

Mantis is a pocket device that **listens** to the Wi-Fi and Bluetooth around you and shows
what it finds: networks, channels, devices, traffic. It is made for learning how wireless
networks behave, auditing your own networks, and finding problems such as crowded channels,
unexpected access points or trackers.

It runs on several ESP32 boards through a hardware abstraction layer: the same firmware
builds for an ESP32-S3 and for an ESP32-C5, the latter with **5 GHz Wi-Fi**. External parts
(display, SD card, battery, real-time clock, radio modules, sensors) are optional and are
detected from the board profile.

Mantis mostly **listens**. One tool, the deauth tool, **transmits** deauthentication frames, for
the standard Wi-Fi audit of networks you own or are authorized to test (802.11w test, handshake
capture). It never jams, never deauthenticates indiscriminately, and never floods the air: the
line is a target you are allowed to test, not the whole band. See
[Responsible use](docs/responsible-use.md).

## Features

| Feature | Status |
|---------|--------|
| Board profiles and hardware abstraction layer (ESP32-S3, ESP32-C5) | Available |
| Serial console with commands, over USB | Available |
| System information: chip, memory, radios | Available |
| 2.8" colour display (SPI, ILI9341) with touch, splash screen, status bar, menu | Available |
| SD card: mount, information, file list | Available |
| Screenshots of the display from the PC | Available |
| Wi-Fi scanner, passive, with CSV export to the SD card | Available (2.4 GHz); 5 GHz with the ESP32-C5 |
| Wi-Fi device tracker: client devices, what they join and the networks they look for | Available |
| Find an access point by its signal (locate); probe-request logger | Available |
| Bluetooth LE scanner with tracker detection (AirTag and Find My, SmartTag, Tile, Chipolo, Google Find My) | Available |
| Battery level in the status bar, check of the divider wiring | Available |
| Real-time clock (DS3231), date, time and time zone set from the touch screen | Available |
| 8-bit parallel displays (2.4", 3.5" ILI9488), push buttons | Planned |
| Packet monitor per channel, capture to SD card in PCAP format with radiotap (Wireshark) | Available |
| Attack detection: deauth flood, evil twin, karma access point, beacon flood | Available |
| Deauthentication and WPA-handshake capture, for authorized testing of your own networks | Available |
| Wired network tools with a W5500 Ethernet module | Planned |
| RFID: read and identify tags | Planned |
| NFC: read and identify tags | Planned |
| 2.4 GHz spectrum view with an nRF24L01+ (receive only) | Planned |
| GPS logging of networks (wardriving) | Planned |
| Install from the browser at [smartilab.it/firmware](https://smartilab.it/firmware/) | Planned |

## Supported boards

| Board | Chip | Radios | Status | Guide |
|-------|------|--------|--------|-------|
| ESP32-S3 Nano N16R8 | ESP32-S3, 2 cores, 16 MB flash, 8 MB PSRAM | Wi-Fi 2.4 GHz, BLE 5 | Reference board | [esp32s3-nano](docs/boards/esp32s3-nano.md) |
| ESP32-C5 mini boards | ESP32-C5, 1 core | Wi-Fi 6 2.4 + 5 GHz, BLE 5 | Builds; pin map in progress | [esp32c5](docs/boards/esp32c5.md) |

Adding a board means writing one profile file: see [the HAL guide](docs/hal.md).

## Quick start

You need [PlatformIO](https://platformio.org/) (the VS Code extension or the command line)
and a USB-C data cable.

```sh
git clone https://github.com/SmartiLabIt/Mantis.git
cd Mantis
pio run -e esp32s3_nano -t upload     # build and flash the ESP32-S3 Nano
pio device monitor                    # open the console, 115200 baud
```

At the `mantis>` prompt type `help`. The first build downloads the ESP32 toolchain and takes a
few minutes. More in [Building and flashing](docs/building.md).

## Documentation

- [Documentation index](docs/README.md)
- [Architecture](docs/architecture.md) · [Hardware abstraction layer](docs/hal.md)
- [Building and flashing](docs/building.md) · [Serial console](docs/cli.md)
- [Boards](docs/boards/) · [Hardware modules](docs/hardware/README.md) · [Tools](docs/tools/README.md)

## Responsible use

Use Mantis only on networks and devices that you own or that you are allowed to test.
Capturing other people's traffic can be a crime even when it is easy to do.
Read [docs/responsible-use.md](docs/responsible-use.md) before using the radio tools.

## License

Mantis is free software, released under the [GNU General Public License v3.0](LICENSE).
You may use, study, change and share it; if you distribute a changed version, you must
publish its source code under the same license.

Copyright © 2026 [SmartiLab](https://smartilab.it).
