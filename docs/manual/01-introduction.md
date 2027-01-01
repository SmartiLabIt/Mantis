[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 1 · Introduction & first boot

Mantis is a pocket multitool for **network security**: reconnaissance and security testing of
your own networks and devices, across many radios at once, in one handheld you can use on its
own in the field. In a single case it carries dual-band Wi-Fi (2.4 **and** 5 GHz), Bluetooth LE,
wired Ethernet, LoRa and the 868 MHz meshes, sub-GHz, NFC, infrared, the 2.4 GHz nRF24 radio and
GPS.

It was built to **study** how these technologies work and to **check the security of your own
network** and the devices on it. That is also why it leaves things out on purpose: there is no
jammer, no "deauth every network", no beacon or Bluetooth spam. Most of the tools only **listen**
— which is what every phone does — and the handful that **transmit** always aim at **one** target
you have chosen and can see. The line is not "receive versus transmit"; it is *a target you own,
versus the whole band and everyone on it*. See [Responsible use](11-responsible-use.md).

## 1.1 Two boards, two bands

Mantis runs on **two microcontrollers** with one job each:

| Board | Role | Has |
|-------|------|-----|
| **ESP32-S3** | The **brain**. It draws the screen, reads the touch and the joystick, writes the SD card, and runs GPS, NFC, infrared, the clock, the battery gauge and Bluetooth. It is the link **master** and the local 2.4 GHz radio when no C5 is attached. | 16 MB flash, 8 MB PSRAM, the display, the SD slot, USB-C on the **left** side |
| **ESP32-C5** | The **radio**. Dual-band Wi-Fi (2.4 **and** 5 GHz) plus the SPI radio modules on one shared bus: W5500 Ethernet, nRF24, CC1101 sub-GHz, SX1262 LoRa. It runs the scans, the monitor, the attacks, the capture and the wired-network tools, and streams the results to the S3. | 8 MB PSRAM, no display, no card, USB-C on the **right** side |

<p align="center"><img src="images/diagram-architecture.svg" alt="ESP32-S3 (the brain) and ESP32-C5 (the radio) joined by a UART link" width="820"></p>

The two boards are joined by a **serial link** (UART, 115200 baud). The C5 does the radio work on
its own and sends **results, not every frame** — one small message per network, station, probe or
alert — so the link is never the bottleneck and the S3 stays responsive. The one exception is a
packet capture, where the C5 streams the bytes over the link to the S3's card; that link is too
slow for a full-rate capture, so over it Mantis captures the **WPA handshake only** (tiny, and the
one thing worth catching). The full story, and why the handshake still reaches 5 GHz this way, is
in [Behind the scenes](02-concepts.md) and in [Dual-radio architecture](../architecture-dual-radio.md).

**On its own, the S3 is still a Mantis.** With no C5 attached it falls back to its own 2.4 GHz
radio and runs the Wi-Fi tools on the air it can reach — you lose 5 GHz, the wired tools and the
C5's SPI radios, not the device.

> The two radios do not yet run at the *same* time: a tool that hops to discover cannot also sit
> still to capture, and the two bands are watched one at a time. Running them together is the next
> step the two-board design opens up.

## 1.2 First power-on

<p align="center"><img src="images/ports.jpg" alt="The ports and controls around the case" width="620"></p>

1. **Power.** Two 18650 cells sit in the battery shield inside the case. The **ON/OFF button** on
   the left side switches the shield on and off. Charge through the shield's own **charging port**
   at the bottom.
2. **Insert the SD card** (micro SD, right side) if you want to keep captures and logs — most of
   the radio tools write to it. FAT32 (up to 32 GB) or exFAT (larger). You can also add it later.
3. **Switch on.** A splash screen shows for about 2.5 seconds (a tap skips it), then the main menu.
4. **Set the clock** the first time (§1.6): the date and time are written into every file name, so
   a capture is easy to find later.

You do **not** need a USB cable for normal use — everything works from the screen. USB-C is for
the bench: the **left** port is the S3's console (updates, screenshots, pulling files off the
card), the **right** port is the C5's.

## 1.3 The menu

The menu has up to three levels — **interface → function → tool** — each with an icon and, on the
interface, the number of tools it holds:

| Interface | What is inside |
|-----------|----------------|
| **Wi-Fi** | Scan (scanner, stations, probes, channels, hidden…), Attack (deauth, handshake), Defense (monitor/threats, evil twin, honeypot, pwnagotchi), and wardriving |
| **Bluetooth** | BLE scanner, beacon, GATT explorer, and the defensive finders (tracker, locator, Flipper detector) |
| **Ethernet** | The wired W5500 tools — they run on the C5 and the S3 shows them |
| **Modules** | The add-on radios and the device settings: GPS, nRF24, NFC, Infrared, Sub-GHz, LoRa, plus Storage, Battery, Display and Clock |
| **Utilities** | Web Browser (SD over Wi-Fi), QR codes, TOTP |
| **System** | System info, Diagnostics, Updates, I2C bus |
| **Power** | The battery page |

An interface with a single function skips that level; a function with a single tool opens it
directly (so System → *System info* is one tap). To **open**, tap down the levels; to go **back**,
use the back button at the top left — it always means "one step back", never a jump.

## 1.4 Touch and joystick

The device is made to be used without a keyboard or a PC. Every feature works two ways:

- **Touch** — a resistive screen, driven by a fingertip or the stylus. Tap a row to open it or to
  see its details; tap the back button (top left) to step out.
- **The 5-way joystick** — Up/Down move the highlight, the centre click (OK) opens, Left is Back,
  Right does what OK does. It drives the on-screen keyboard and the capture screens too, so you
  never have to touch the glass if you would rather not.

The **footer** of every page spells out what the keys do there (for example `↑↓ move   → or OK
open`). When a tool needs text — a Wi-Fi password, a name for a saved signal — an **on-screen
keyboard** opens; a password shows as stars.

## 1.5 The status bar

Every screen carries the same bar at the top. The right-hand icons tell you the state of the
device at a glance:

| Icon | Meaning |
|------|---------|
| Clock | The time (§1.6) |
| Blue SD | A card is mounted |
| GPS ring | Grey = no data, orange = searching, green = fix (with the satellite count) |
| Link arrow | The S3↔C5 link: green = up, red = down |
| Active tool | A Wi-Fi, radio or sub-GHz icon while that kind of tool is running |
| Access-point | The SD-over-Wi-Fi share is up |
| Wired-LAN | The W5500 Ethernet link is up |
| Battery | The level, coloured by charge |

The bar refreshes once a second.

## 1.6 The essentials: SD card, clock, battery

**SD card.** The card holds everything the tools record, under a `/mantis` folder. Mantis cannot
tell when a card is put in or taken out, so after inserting one use the **Mount** button (Modules →
Storage → SD card), and before removing it **unmount** it, so no file is left half-written. What
each file is, and how to get it onto a computer, is [Part 3](03-device-to-pc.md); browsing and
formatting the card is in [Utilities](09-utilities.md).

**Clock.** With the DS3231 real-time clock fitted, the time survives restarts and power cuts. Set
it once on **Modules → Clock**: the date, the time and your **time zone** (summer time is handled
for you). The time shows in the status bar and is written into every file name.

**Battery.** Mantis estimates the level from the **voltage** of the cells and shows it in the
status bar — green, orange below 30 %, red below 15 %. Because it reads the voltage, the number
sits **high while the charger is connected** (charging lifts the voltage above its resting value);
the true charge state is shown by the **LEDs on the battery shield itself**. The [Battery
page](10-system.md#104-battery) explains the gauge and the `battery test` that checks its wiring.

## 1.7 First check: Diagnostics

<p align="center">
  <img src="../images/ui-diagnostics-s3.png" alt="Diagnostics, S3 tab, every module UP" width="220">
  <img src="../images/ui-diagnostics-c5.png" alt="Diagnostics, C5 tab, every module UP" width="220">
</p>

**System → Diagnostics** asks each module of both boards whether it answers, with a tab for the S3
and one for the C5. A part the board profile expects but that is missing or silent reads **DOWN**.
It is the quickest way to confirm a fresh build — or to find a loose module later. The full row-by-
row list is in [System](10-system.md#102-diagnostics).

---

◀ [Manual index](README.md) · Next: [2 · Behind the scenes](02-concepts.md) ▶
