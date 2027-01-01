<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/brand/banner-dark.svg">
    <img src="assets/brand/banner-light.svg" alt="Mantis by SmartiLab" width="340">
  </picture>
</p>

<p align="center">
  <b>An open-source pocket multitool for network security, with two microcontrollers:<br>
  an ESP32-S3 and an ESP32-C5.</b>
</p>

<p align="center">
  It covers Wi-Fi on 2.4 and 5 GHz, Bluetooth LE and wired Ethernet,<br>
  and adds sub-GHz, LoRa, 2.4 GHz, NFC, infrared and GPS modules.<br>
  On LoRa it works with the Meshtastic, MeshCore and Reticulum meshes.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/license-GPL--3.0-A0D65A?style=for-the-badge" alt="GPL-3.0">
  <img src="https://img.shields.io/badge/ESP32--S3%20%7C%20ESP32--C5-1A1A1A?style=for-the-badge&logo=espressif&logoColor=white" alt="ESP32-S3 and ESP32-C5">
  <img src="https://img.shields.io/badge/PlatformIO-build-F5822A?style=for-the-badge&logo=platformio&logoColor=white" alt="PlatformIO">
  <img src="https://img.shields.io/badge/OTA-auto%20updates-00897B?style=for-the-badge" alt="Automatic updates over the air">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Wi--Fi-2.4%20%2B%205%20GHz-2EA44F?style=for-the-badge" alt="Wi-Fi 2.4 and 5 GHz">
  <img src="https://img.shields.io/badge/Bluetooth-LE-0A7BD6?style=for-the-badge&logo=bluetooth&logoColor=white" alt="Bluetooth LE">
  <img src="https://img.shields.io/badge/Ethernet-W5500-E67E22?style=for-the-badge" alt="Ethernet W5500">
  <img src="https://img.shields.io/badge/LoRa-868%20MHz-8E44AD?style=for-the-badge" alt="LoRa 868 MHz">
  <img src="https://img.shields.io/badge/Mesh-Meshtastic%20%C2%B7%20MeshCore%20%C2%B7%20Reticulum-6C3483?style=for-the-badge" alt="Meshtastic, MeshCore and Reticulum">
  <img src="https://img.shields.io/badge/Sub--GHz-433%20MHz-C0392B?style=for-the-badge" alt="Sub-GHz 433 MHz">
  <img src="https://img.shields.io/badge/nRF24-2.4%20GHz-CB4335?style=for-the-badge" alt="nRF24 2.4 GHz">
  <img src="https://img.shields.io/badge/NFC-13.56%20MHz-16A085?style=for-the-badge" alt="NFC 13.56 MHz">
  <img src="https://img.shields.io/badge/Infrared-38%20kHz-B7950B?style=for-the-badge" alt="Infrared 38 kHz">
  <img src="https://img.shields.io/badge/GPS-NEO--6M-34495E?style=for-the-badge" alt="GPS NEO-6M">
</p>

<p align="center">
  <a href="LICENSE">GPL-3.0</a> ·
  <a href="https://smartilab.it/mantis/">Project page</a> ·
  <a href="docs/build-your-own.md">Build your own</a> ·
  <a href="docs/hardware/README.md#hardware-used-in-the-reference-build">Where to buy the parts</a> ·
  <a href="docs/manual/README.md">User Manual</a> (<a href="https://github.com/SmartiLabIt/Mantis/raw/main/docs/manual/Mantis-User-Manual.pdf">PDF</a>) ·
  3D case on <a href="https://makerworld.com/en/models/3942326-mantis-esp32-security-multitool">MakerWorld</a> and
  <a href="https://www.printables.com/model/1983664-mantis-esp32-security-multitool-dual-band-wi-fi-lo">Printables</a> ·
  <a href="docs/README.md">Documentation</a> ·
  <a href="docs/responsible-use.md">Responsible use</a> ·
  <a href="https://smartilab.it">SmartiLab</a>
</p>

<p align="center">
  <img src="docs/images/mantis-cover.jpg" width="760" alt="Mantis in its 3D-printed case: two boards, dual-band Wi-Fi, the LoRa meshes and its main tools">
</p>

<p align="center">
  <sub><i>Mantis in its 3D-printed case.</i></sub>
</p>

<p align="center">
  <img src="assets/rotation.gif" width="480" alt="Mantis turning slowly on a turntable: front, sides and back of the real device">
</p>

<p align="center">
  <sub><i>All the way around: front, sides and back.</i></sub>
</p>

<p align="center">
  <img src="assets/demo.gif" width="300" alt="Mantis menus and tools: Wi-Fi on 2.4 and 5 GHz, Bluetooth, wired network, LoRa, NFC, infrared and sub-GHz">
</p>

<p align="center">
  <sub><i>The on-device menus, captured over USB from an ESP32-S3 Nano.</i></sub>
</p>

---

## Why Mantis

- **Two bands.** The ESP32-C5 covers 2.4 **and** 5 GHz, where many home and office networks are today.
- **Wired too.** An Ethernet port shows which devices, services and switch are on the network.
- **Made to notice.** It points out rogue access points, unusual traffic and trackers that stay near you.
- **On its own.** Touch screen, joystick, battery and SD card: no phone and no PC needed in the field.

## What Mantis is

Mantis is a pocket device that **listens** to the Wi-Fi and Bluetooth around you and shows
what it finds: networks, channels, devices, traffic. It is made for learning how wireless
networks behave, auditing your own networks, and finding problems such as crowded channels,
unexpected access points or trackers.

It runs on several ESP32 boards through a hardware abstraction layer: the same firmware
builds for an ESP32-S3 and for an ESP32-C5, the latter with **5 GHz Wi-Fi**. External parts
(display, SD card, battery, real-time clock, radio modules, Ethernet, sensors) are optional and
are detected from the board profile.

Mantis mostly **listens**. A few tools **transmit**, for targeted, authorized testing of your own
equipment: the deauth tool (Wi-Fi handshake capture), the wired ARP-MITM, MouseJack keystroke
injection (nRF24), writing, cloning or emulating an NFC tag, and replaying an infrared or a sub-GHz
remote of yours. On LoRa, messaging, the range test and the beacon talk to your own Mantis units, the
Meshtastic and MeshCore nodes take part in those meshes as ordinary nodes, and Reticulum's RNode sends
what a computer hands it - every send within the duty cycle of the band. It never jams, never
deauthenticates indiscriminately, and never floods the air: the line is a target you are allowed to
test, not the whole band. See [Responsible use](docs/responsible-use.md).

## Two boards, two radios

Mantis runs across two boards: the **ESP32-S3** drives the display, the SD card, GPS, NFC,
infrared and the interface, while the **ESP32-C5** is the Wi-Fi radio with both **2.4 and 5 GHz**,
carries the SPI radio modules (W5500 Ethernet, nRF24, CC1101, SX1262 LoRa) and does all the Wi-Fi work — scan,
monitor, attacks and capture — streaming its results back to the S3 over a **UART link** (the S3 is
the master). The complete wiring is in the [wiring map](docs/hardware/wiring.md), the enclosure in
[Case 3D](docs/hardware/case.md). A standalone S3 falls back to its own 2.4 GHz radio. Running
both radios at the same time — watch one band while acting on another, follow a target on one
channel while scanning the other, cover 2.4 and 5 GHz together — is the next step; the two radio
signals above the mantis in the logo stand for it. See
[the dual-radio architecture](docs/architecture-dual-radio.md).

## Highlights

<table>
<tr>
<td width="33%" valign="top">
🟩 <strong>Wi-Fi scanner</strong><br>
<sub>SSID, channel, encryption and signal — 2.4 and 5 GHz (5 GHz on the ESP32-C5).</sub>
</td>
<td width="33%" valign="top">
🟩 <strong>Channel &amp; signal</strong><br>
<sub>2.4 GHz congestion, and one access point's signal watched over time.</sub>
</td>
<td width="33%" valign="top">
🟥 <strong>Packet monitor</strong><br>
<sub>Per-channel traffic, capture to SD in PCAP format for Wireshark.</sub>
</td>
</tr>
<tr>
<td valign="top">
🟥 <strong>Deauth &amp; handshake</strong><br>
<sub>Authorized WPA-handshake / PMKID capture on your own networks.</sub>
</td>
<td valign="top">
🟪 <strong>Attack detection</strong><br>
<sub>Deauth flood, evil twin, karma access point, beacon flood.</sub>
</td>
<td valign="top">
🟪 <strong>Honeypot</strong><br>
<sub>A decoy access point that logs who tries to connect.</sub>
</td>
</tr>
<tr>
<td valign="top">
🟦 <strong>Bluetooth LE scanner</strong><br>
<sub>Devices nearby, and their services over a GATT connection.</sub>
</td>
<td valign="top">
🟦 <strong>Tracker detection</strong><br>
<sub>AirTag, SmartTag, Tile, Chipolo and Google Find My tags.</sub>
</td>
<td valign="top">
🟦 <strong>Flipper spotting</strong><br>
<sub>Finds Flipper Zero units advertising nearby.</sub>
</td>
</tr>
<tr>
<td valign="top">
🟧 <strong>Wired Ethernet</strong><br>
<sub>A W5500 module brings up the link and gets an address by DHCP.</sub>
</td>
<td valign="top">
🟧 <strong>Network scan</strong><br>
<sub>Join a network, read the link, scan a host's open ports.</sub>
</td>
<td valign="top">
🟨 <strong>Touch UI · SD · clock</strong><br>
<sub>2.8" colour touch display with an on-screen keyboard, SD card, real-time clock and battery.</sub>
</td>
</tr>
<tr>
<td valign="top">
🟦 <strong>NFC (PN532)</strong><br>
<sub>Read, dump, edit, clone, write, format, NTAG password and emulate 13.56 MHz tags.</sub>
</td>
<td valign="top">
🟥 <strong>2.4 GHz (nRF24)</strong><br>
<sub>Spectrum with jammer detection; MouseJack detect, keystroke injection and packet capture.</sub>
</td>
<td valign="top">
🟩 <strong>GPS &amp; infrared</strong><br>
<sub>Position and wardriving to WiGLE; receive and replay infrared remotes.</sub>
</td>
</tr>
<tr>
<td valign="top">
🟩 <strong>LoRa survey</strong><br>
<sub>868 MHz activity and spreading factor, the known networks named, a waterfall of the band.</sub>
</td>
<td valign="top">
🟦 <strong>LoRa meshes</strong><br>
<sub>Meshtastic and MeshCore nodes; Reticulum announces, and an RNode for a computer.</sub>
</td>
<td valign="top">
🟦 <strong>LoRa between units</strong><br>
<sub>Encrypted messaging; a range test and a test beacon for the distance and the coverage.</sub>
</td>
</tr>
<tr>
<td valign="top">
🟥 <strong>Sub-GHz (CC1101)</strong><br>
<sub>Capture, scan and replay your own 433 MHz fixed-code remotes.</sub>
</td>
<td valign="top">
🟨 <strong>SD card over Wi-Fi</strong><br>
<sub>Download the recordings from a phone or PC without taking the card out.</sub>
</td>
<td valign="top">
🟨 <strong>Codes on the screen</strong><br>
<sub>Two-factor codes (TOTP) and QR codes.</sub>
</td>
</tr>
</table>

## Supported boards

| Board | Chip | Radios | Status | Guide |
|-------|------|--------|--------|-------|
| **ESP32-S3 Nano N16R8** | ESP32-S3, 2 cores, 16 MB flash, 8 MB PSRAM | Wi-Fi 2.4 GHz, BLE 5 | Brain and link master; runs standalone | [esp32s3-nano](docs/boards/esp32s3-nano.md) |
| **Waveshare ESP32-C5-WIFI6-KIT** (or DevKitC-1) | ESP32-C5, 1 core, 8 MB PSRAM (in the ESP32-C5HR8) | Wi-Fi 6 (2.4 + 5 GHz), BLE 5 | Wi-Fi radio and the SPI radio modules: runs the Wi-Fi and wired-network tools and streams to the S3 over the link | [esp32c5](docs/boards/esp32c5.md) |

Adding a board means writing one profile file: see [the HAL guide](docs/hal.md).

## Full feature list

Everything listed as available runs on the reference build. What changed, version by version, is in
[CHANGES.md](CHANGES.md).

<details>
<summary><strong>Show every feature</strong></summary>

| Feature | Status |
|---------|--------|
| Board profiles and hardware abstraction layer (ESP32-S3, ESP32-C5) | Available |
| Serial console with commands, over USB | Available |
| System information: chip, memory, radios | Available |
| Diagnostics: a check of the modules of both boards, UP or DOWN, also while building the device | [Available](docs/tools/sysinfo.md#diagnostics-screen) |
| 2.8" colour display (SPI, ILI9341) with touch, splash screen, status bar, menu | Available |
| SD card: mount, information, browse the folders, erase, a file in hex; copy a file to the PC over USB | [Available](docs/tools/storage.md) |
| SD card over Wi-Fi: a web file browser to list, download, delete and format from a phone or PC, without taking the card out | [Available](docs/tools/webshare.md) |
| Screenshots of the display from the PC | Available |
| Utilities: two-factor codes (TOTP) and QR codes on the screen | Available |
| Wi-Fi scanner, passive, with CSV export to the SD card | Available (2.4 GHz); 5 GHz with the ESP32-C5 |
| Wi-Fi device tracker: client devices, what they join and the networks they look for | Available |
| Find an access point by its signal (locate); probe-request logger | Available |
| Channel congestion and one access point's signal over time | Available |
| Hidden-SSID reveal from the frames that carry the name | Available |
| WPS check: which access points leave it on | Available |
| Detection of Pwnagotchi units and of Bluetooth pop-up spam | Available |
| iBeacon and Eddystone decoder | Available |
| Bluetooth LE scanner with tracker detection (AirTag and Find My, SmartTag, Tile, Chipolo, Google Find My) | Available |
| Bluetooth GATT: connect to a device and list its services | Available |
| Flipper Zero and SmartiLab-device spotting | Available |
| Battery level in the status bar, check of the divider wiring | Available |
| Real-time clock (DS3231), date, time and time zone set from the touch screen or from the GPS | Available |
| Packet monitor per channel, capture to SD card in PCAP format with radiotap (Wireshark) | Available |
| Attack detection: deauth flood, evil twin, karma access point, beacon flood | Available |
| Deauthentication and WPA-handshake / PMKID capture, for authorized testing of your own networks | Available |
| Honeypot: decoy access point that logs connection attempts | Available |
| Wired Ethernet with a W5500 module: link state and DHCP address | Available |
| Network scan: join a network, read the link, scan a host's open ports | Available |
| More wired tools: device discovery, service discovery, port scan over the wire, ARP watch, LLDP/CDP neighbours, ARP-MITM | Available |
| NFC (PN532): read, dump to SD, on-device hex editor, MIFARE key dictionary, clone, write, format, NTAG password, card emulation | Available |
| 2.4 GHz (nRF24L01+): spectrum analyser with jammer detection; MouseJack dongle detect, keystroke injection and packet capture to SD | Available |
| Infrared (38 kHz IR receiver + 940 nm LED via a 2N2222): learn, replay, save and reload remotes, universal TV power-off | Available |
| Sub-GHz (CC1101, 433 MHz, on the C5): capture, scan and replay your own fixed-code remotes | [Read/Replay, Frequency scan, Saved signals](docs/tools/subghz.md) |
| LoRa (SX1262, 868 MHz, on the C5): a Monitor that shows the activity and finds which spreading factor a transmission uses, a Sniffer that reads the packets and records them to the SD card, a Scanner that visits the frequencies of the known networks (LoRaWAN, Meshtastic, MeshCore, Reticulum) and names those on the air, a Waterfall of the activity across the band over time, a Logger that records the activity with the GPS position to a CSV, Messaging: short encrypted text between Mantis units, duty-cycle aware, a Range test: ping and echo with the signal both ways against the distance, a Beacon: a test beacon one way, the beacons missed and where they were heard, and a Meshtastic and a MeshCore node: the nodes heard, the chat of the public and your own channels, direct messages encrypted and acknowledged, in a shared chat look, and Reticulum: the destinations announced, with their signatures checked, and an RNode for a computer running Reticulum over USB | [Monitor, Sniffer, Scanner, Waterfall, Logger, Messaging, Range test, Beacon, Meshtastic, MeshCore, Reticulum](docs/tools/lora.md) |
| On-screen keyboard and navigation-joystick support, so every tool works from the device alone | Available |
| GPS (NEO-6M): position and UTC time; exclusion zones where the tools log no position; wardriving to a WiGLE CSV, with points of interest; the position of the LoRa Logger's rows | Available |
| Update over the air from smartilab.it, both boards in about a minute and a half, the C5 fetching for both over its Wi-Fi (2.4 or 5 GHz) or its cable: a signed ticket, the version and the partition table checked, both new versions written and checked before either starts, kept by both boards together or given up by both; with the check at start turned on, a notice when a new version is out | [Available](docs/tools/update.md) |
| Install from the browser at [smartilab.it/firmware](https://smartilab.it/firmware/#mantis), both boards | [Available](docs/install.md) |

</details>

## Build your own

[**Build your own Mantis**](docs/build-your-own.md) takes you from the list of the parts to the working
device: what to get, what to print, how to flash the two boards, how to wire and test one module at a
time, how to assemble it. An ESP32-S3 Nano with the display is enough to start.

## Quick start

The firmware installs from the browser with the Web Flasher, with nothing to set up, at
[smartilab.it/firmware](https://smartilab.it/firmware/#mantis): choose the board, connect the cable,
install - the C5 first, then the S3 ([step by step](docs/install.md)). After that, the device updates itself over Wi-Fi or the
cable from System → Updates ([update](docs/tools/update.md)); without internet on the device, the Web Flasher
in the browser is always there. The project page
[smartilab.it/mantis](https://smartilab.it/mantis/) gathers everything — the source, the 3D model and a
ready-made device to order.

To build it from the source, you need [PlatformIO](https://platformio.org/) (the VS Code extension or the
command line) and a USB-C data cable.

```sh
git clone https://github.com/SmartiLabIt/Mantis.git
cd Mantis
pio run -e esp32s3_nano -t upload     # build and flash the ESP32-S3 Nano
pio run -e esp32c5 -t upload          # build and flash the ESP32-C5, if you have it
pio device monitor                    # open the console, 115200 baud
```

At the `mantis>` prompt type `help`. The first build downloads the ESP32 toolchain and takes a
few minutes. More in [Building and flashing](docs/building.md).

## Documentation

- **User Manual** — [online](docs/manual/README.md) or [download PDF](https://github.com/SmartiLabIt/Mantis/raw/main/docs/manual/Mantis-User-Manual.pdf): how to use every tool, the concepts behind them, and the PC-side workflow
- [Build your own](docs/build-your-own.md) · [Documentation index](docs/README.md)
- [Architecture](docs/architecture.md) · [Hardware abstraction layer](docs/hal.md)
- [Building and flashing](docs/building.md) · [Serial console](docs/cli.md)
- [Boards](docs/boards/) · [Hardware modules](docs/hardware/README.md) · [Tools](docs/tools/README.md)
- [Wiring map](docs/hardware/wiring.md) · [Case 3D](docs/hardware/case.md)

## Responsible use

Use Mantis only on networks and devices that you own or that you are allowed to test.
Capturing other people's traffic can be a crime even when it is easy to do.
Read [docs/responsible-use.md](docs/responsible-use.md) before using the radio tools.

## License

The firmware and the documentation are free software, released under the
[GNU General Public License v3.0](LICENSE).
You may use, study, change and share them; if you distribute a changed version of the firmware, you must
publish its source code under the same license.

The **3D files of the case** have a license of their own,
[CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/): print them, change them and share
them, with credit and under the same license, but not for commercial use. Details in
[Case 3D](docs/hardware/case.md#license).

Copyright © 2026 [SmartiLab](https://smartilab.it).
