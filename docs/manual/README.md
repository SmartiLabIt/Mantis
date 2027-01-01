[Home](../../README.md) · [Documentation](../README.md)

# Mantis — User Manual

<p align="center"><img src="images/cover.jpg" alt="Mantis: ESP32-S3 + ESP32-C5, two boards, two bands, one tool" width="760"></p>

The complete guide to using Mantis: what every tool does, how to drive it from the
device, what happens on the radio behind the scenes, and what to do afterwards on a
computer with the files it records. If you only want to **build** one, start from
[Build your own](../build-your-own.md); this manual is about **using** the finished device.

**[Download this manual as a PDF](Mantis-User-Manual.pdf)** — the whole manual in one file, for
offline reading or printing.

> **One rule above all.** Mantis listens to radio traffic, and a few of its tools transmit.
> Listening to the air around you is what every phone does; transmitting at, or reading the
> traffic of, a network or device you do not own is a crime in most countries. Use the
> transmitting tools only on your own equipment, or where you have **written** permission.
> The short version is in every chapter; the full version is
> [Responsible use & the law](11-responsible-use.md).

## How this manual is organised

It is written to be read in order the first time, then used as a reference. The first three
parts are about the device as a whole; the rest is one part per **interface** of the menu
(Wi-Fi, Ethernet, Bluetooth, Modules, LoRa, Utilities, System), each explaining every tool it
holds — what it is for, the concept behind it, how to use it on the screen and from the
console, and the files it leaves on the SD card.

| # | Part | What it covers |
|---|------|----------------|
| 1 | [Introduction & first boot](01-introduction.md) | What Mantis is, the two-board design, first power-on, the menu, touch and joystick, the status bar, SD card, clock and battery |
| 2 | [Behind the scenes](02-concepts.md) | The ideas the tools are built on: promiscuous mode and channel hopping, the WPA handshake, PMF, PCAP, ARP and man-in-the-middle, evil twins, MouseJack, sub-GHz replay, LoRa and the meshes, NFC — what they are and why they matter |
| 3 | [From the device to the PC](03-device-to-pc.md) | Getting the recorded files off the card (USB and Wi-Fi), what each file is, and what to do with it on a computer: Wireshark, aircrack-ng, hashcat, the wardriving map |
| 4 | [Wi-Fi](04-wifi.md) | Scanner, stations, probes, channels, hidden networks, the packet monitor and attack detection, deauth and handshake capture, evil twin, honeypot, pwnagotchi, wardriving, WPS |
| 5 | [Wired LAN (Ethernet)](05-wired-lan.md) | The W5500 wired tools: link, host discovery, service and port scan, LLDP, the targeted ARP man-in-the-middle and ARP watch |
| 6 | [Bluetooth LE](06-bluetooth.md) | BLE scanner, GATT explorer, advertising beacon, and the defensive tools: tracker finder, device locator, Flipper detector |
| 7 | [Modules](07-modules.md) | The add-on radios on the screen: GPS, nRF24 and MouseJack, NFC, infrared, sub-GHz |
| 8 | [LoRa (868 MHz)](08-lora.md) | The eleven LoRa tools: monitor, sniffer, scanner, waterfall, logger, messaging, range test, beacon, and the Meshtastic, MeshCore and Reticulum nodes |
| 9 | [Utilities](09-utilities.md) | SD card over Wi-Fi (the web file browser), QR codes, TOTP codes, the storage browser |
| 10 | [System](10-system.md) | System information, diagnostics, updates over the air, the battery page, the clock, the I2C scanner |
| 11 | [Responsible use & the law](11-responsible-use.md) | What Mantis does and does not do, the rules of thumb, and the law |

## The device at a glance

<p align="center"><img src="images/everything-on-board.jpg" alt="Every part of Mantis named around the device" width="760"></p>

Mantis is a pocket multitool for network security, built on **two microcontrollers**: an
**ESP32-S3** that is the brain — display, touch, SD card, GPS, NFC, infrared, clock, battery,
Bluetooth — and an **ESP32-C5** that is the radio — dual-band Wi-Fi (2.4 **and** 5 GHz) and the
SPI radios (Ethernet, nRF24, sub-GHz, LoRa). The two talk over a serial link; the S3 shows
what the C5 hears. A standalone S3 still works, on its own 2.4 GHz radio. Why it is built this
way, and what that buys you, is [Part 1](01-introduction.md).

Everything is driven from the **2.8" touch screen** and the **5-way joystick** — the device is
made to be used on its own, in the field. The USB console exists for the bench and for getting
files off the card; every console command in this manual has a screen that does the same thing.

<p align="center"><img src="images/top-tools.jpg" alt="The headline tools of Mantis" width="760"></p>

## A note on the screenshots

The screen photographs blue, but the interface is **green on black** (`#BBFA15`, the green of
the logo). The screenshots in this manual are read from the device over USB, so they show the
real pixels, sharper than a photo of the glass.

---

Next: [1 · Introduction & first boot](01-introduction.md) ▶
