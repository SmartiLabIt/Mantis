[Home](../../README.md) · [Documentation](../README.md) · [Manual index](README.md)

# 10 · System

The device's own information and settings: what it is made of, whether every module answers, how it
updates itself, and the battery, clock, I2C bus and display.

## 10.1 System information

Shows what the device is made of and how it is doing: the chip (model, revision, cores, clock), the
memory (flash, PSRAM, free heap and its lowest since start), the radios, the Wi-Fi MAC, **why it last
started** (power on, restart, crash, watchdog, brownout), the uptime, the time, the battery, and the
firmware version with its git commit and build date.

A reset caused by *crash*, *watchdog* or *brownout* is worth a look — brownout means the supply voltage
dropped, often a weak USB cable or a low battery.

- **Screen:** **System info** (System). **Console:** `info`; `board` shows the board profile (its
  capabilities and the pins that must not be wired) — use it before wiring a new part.

## 10.2 Diagnostics

Asks **each module of both boards** whether it answers, with a tab for the **S3** and one for the **C5**.
A part the board profile expects but that is missing or silent reads **DOWN** — the quickest way to
confirm a build or find a loose module.

<p align="center">
  <img src="../images/ui-diagnostics-s3.png" alt="Diagnostics S3 tab" width="220">
  <img src="../images/ui-diagnostics-c5.png" alt="Diagnostics C5 tab" width="220">
</p>

| Board | Checks |
|-------|--------|
| **S3** | Display, Touch, SD card, I2C bus, NFC, Infrared, GPS, Wi-Fi, BLE, Link to C5 |
| **C5** | Wi-Fi, nRF24, Sub-GHz, LoRa, Ethernet |

Each row asks the part itself (for example the Ethernet row reads the W5500's version register). Three
parts have no row and are checked from the console: the **joystick** (`joy`), the **DS3231 clock**
(`i2c`, address 0x68) and the **battery** (`battery`).

- **Screen:** **Diagnostics** (System) — tap the S3 or C5 tab.

## 10.3 Updates (OTA)

Installs the version released on [smartilab.it](https://smartilab.it/firmware/#mantis) on **both boards**,
without a cable. The S3 runs it; the **C5 is the device's way to the internet** for both boards — its
Wi-Fi (2.4 or 5 GHz) or a cable on its Ethernet. The two boards always run the **same** version and
update together.

**Before updating:**

- Both boards on the link (the C5 must answer, 0.1.7 or later). A device being built, with no C5 yet, is
  installed from the PC instead.
- A network with internet: **Change** lists the networks the C5 hears (both bands); tap one and type its
  password, and it is saved only if the C5 could join. Or plug a cable into the C5's Ethernet — nothing
  to set.
- **Connect the charger** before installing, so the device does not switch off halfway (the screen asks
  for it). A power cut does not break a board, but the update has to be done again.

**How it is kept safe:** the device fetches a **signed ticket** for each board and checks the signature,
the product, the board and chip, that it is newer, and that the partition table matches — nothing is
installed unless both boards check out. Only the **app** is written (into the free slot); the
bootloader, partition table and your settings (touch calibration, saved networks) are untouched. A new
app starts **on trial** and is **kept** only once it runs cleanly; if it crashes, the bootloader goes
back to the previous one, and the two boards always end on the same version.

**Check at start** (off by default) checks once as the menu appears and, if there is a new version, asks
before doing anything. **News** shows what a version brings.

The very **first** firmware of a home-built device is installed from a PC with the **Web Flasher** in the
browser — see [Install from the browser](../install.md); later versions go over the air.

- **Screen:** **Updates** (System) — Internet connection / Change, Current version, Check for updates,
  Install / News, Check at start.
- **Console:** `update`, `update check [wifi|lan]`, `update install`, `update auto on|off`.

## 10.4 Battery

Measures the battery and shows its level in the status bar. It is an **estimate from the voltage**: two
resistors halve the cell voltage onto an analog pin, Mantis averages many readings and maps the voltage
to a percentage on a Li-ion rest curve. Because it reads the voltage, the number sits **high while
charging** (the charger lifts the voltage); read the **LEDs on the battery shield** for the true charge
state. The icon is green, orange below 30 %, red below 15 %; `--` means no cell or an unwired divider.

- **Screen:** **Battery** (Power / Modules → Battery).
- **Console `battery`:** `battery`; `battery test` checks the divider's wiring without a multimeter.

## 10.5 Clock

Keeps the date and time, shown in the status bar and written into the files the tools save. With the
**DS3231** real-time clock fitted, the time survives restarts and power cuts. Mantis keeps the time in
**UTC** and shows it in the **time zone** you choose, so the clock never needs changing for summer time.

- **Where the time comes from:** the real-time clock at start; **by hand** on the Clock screen or
  `time set`; from the **GPS** (`gps time`, or **Set clock** on the GPS screen); or from the PC with
  `tools/settime.py COM9`.
- **Screen:** **Clock** (Modules → Clock) — **Set date and time** (each field with −/+), **Time zone**
  (a list of ready-made zones). It also shows the DS3231's temperature.
- **Console `time`:** `time`, `time set 2026-12-05 21:30`, `time zones`, `time zone <n>`.

## 10.6 I2C bus

Lists what answers on the **I2C bus**, with the usual part at each address — the first check after wiring
a module like the clock or the NFC reader. The bus runs at 100 kHz (safe with long wires); several
modules share it, each at its own address (0x24 PN532 NFC, 0x68 DS3231 clock, 0x57 its EEPROM, and
others).

- **Screen:** **I2C bus** (System). **Console `i2c`:** `i2c`.
- "No device answers" → check SDA and SCL (not swapped), the 3.3 V supply and GND.

## 10.7 Display & touch

The 240 × 320 touch screen is driven by a fingertip or the stylus. Two settings live under **Modules →
Display**:

- **Touch calibration** — recalibrate the resistive touch if taps land off-target (`touchcal` on the
  console).
- **Brightness** — the backlight level, kept across restarts (`bright [0-100]`).

Navigation (touch and the 5-way joystick), the status bar and the on-screen keyboard are covered in
[1 · Introduction](01-introduction.md#14-touch-and-joystick). Screenshots for documentation are read
from the device over USB with `tools/screenshot.py`.

---

◀ Previous: [9 · Utilities](09-utilities.md) · [Manual index](README.md) · Next: [11 · Responsible use](11-responsible-use.md) ▶
