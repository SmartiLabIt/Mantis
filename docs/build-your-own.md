# Build your own Mantis

Everything you need to build a Mantis, in the order you need it: the parts, the prints, the firmware,
the wiring, the assembly and the final check. Each step links to the page with the details.

<img src="images/case-outside.png" alt="Mantis in its Mantide case: front, back, left side and right side" width="760">

[Parts](#1-get-the-parts) · [Print](#2-print-the-case) · [Firmware](#3-flash-the-two-boards) ·
[Wiring](#4-wire-and-test-one-module-at-a-time) · [Assembly](#5-assemble) · [Final check](#6-final-check)

**You do not need everything at once.** An ESP32-S3 Nano with the display is already a working Mantis,
with Wi-Fi at 2.4 GHz and Bluetooth. The ESP32-C5 adds 5 GHz, and every other module adds its own
tools: a part that is missing only leaves its tool out.

## 1. Get the parts

The modules below are the ones of the reference build: the pins, the posts of the case and the firmware
are made for them. The same module is sold under many names, so check the chip, the size and the header.

### Boards

| Qty | Part | What to check |
|----:|------|---------------|
| 1 | **ESP32-S3 Nano N16R8** | ESP32-S3R8, 16 MB of flash, 8 MB of octal PSRAM, USB-C, Arduino Nano format |
| 1 | **Waveshare ESP32-C5-WIFI6-KIT-N32R8-U** | the `-U` version, with the connector for an external antenna; 2.4 and 5 GHz |

### Modules

| Qty | Part | What to check | Adds |
|----:|------|---------------|------|
| 1 | **2.8" TFT SPI 240 × 320 V1.2** (MSP2807) | ILI9341 display, XPT2046 resistive touch, SD slot; 86 × 50 mm, 14-pin and 4-pin headers | screen, touch, SD card |
| 1 | **5-way joystick** | 41 × 25 mm, 8 right-angle pins: `COM UP DWN LET RHT MID SET RST` | navigation without touch |
| 1 | **PN532 V3** NFC | I²C, with the two-way DIP switch and the 4-pin and 8-pin headers | NFC 13.56 MHz |
| 1 | **GY-NEO6MV2** GPS | u-blox NEO-6M, 25 × 35 mm, with its ceramic patch antenna | position, wardriving |
| 1 | **DS3231** clock (ZS-042) | I²C, with the CR2032 holder | correct time without network |
| 1 | **W5500** Ethernet | 55 × 28 mm, RJ45, 2 × 5 header | wired-network tools |
| 1 | **nRF24L01+ PA+LNA** | 41 × 15 mm, SMA connector, 2 × 4 header | 2.4 GHz spectrum, MouseJack |
| 1 | **Ebyte E07-M1101D-SMA** | CC1101, 433 MHz, 2 × 4 header | [sub-GHz](tools/subghz.md) |
| 1 | **VS1838B** IR receiver | 38 kHz, 3 pins | learning infrared remotes |
| 1 | **Waveshare Core1262-868M** | SX1262, 868 MHz, 21 × 26 mm — *optional* | LoRa: activity monitor, packet sniffer, network scanner, band waterfall, GPS logger, messaging, range test, test beacon, Meshtastic and MeshCore nodes, Reticulum reader and RNode; on the C5 |

### Power

| Qty | Part | What to check |
|----:|------|---------------|
| 1 | **V8 battery shield for two 18650 cells** | cells **in parallel**, protection, 5 V output, charging socket, K1 key that turns it on and off |
| 2 | **18650 Li-ion cells** | same model and same age |
| 1 | **Push button, 8 × 8 mm, momentary** | springs back when released, with its cap: ON/OFF, wired to the K1 key of the shield |
| 2 | **SS34** Schottky diodes | one per board |

### Small parts

| Qty | Part | Where it goes |
|----:|------|---------------|
| 3 | 1 kΩ resistor | 2 on the link between the boards (TX and RX), 1 on the IR transmitter |
| 1 | 330 Ω resistor | reset wire of the link (S3 GPIO 9 → C5 EN) |
| 2 | 10 kΩ resistor | 1 on the CC1101 chip-select, 1 on the IR transmitter |
| 2 | 100 kΩ resistor | battery level |
| 1 | 47 Ω resistor | IR transmitter |
| 2 | 100 nF ceramic capacitor | 1 on the battery level, 1 on the nRF24 |
| 1 | 100 µF electrolytic capacitor | nRF24 |
| 1 | 2N2222 transistor | IR transmitter |
| 1 | 940 nm infrared LED, 5 mm | IR transmitter |

### Antennas, cards and cables

| Qty | Part | For |
|----:|------|-----|
| 1 | 2.4 GHz antenna, SMA | nRF24 |
| 1 | 433 MHz antenna, SMA | CC1101 |
| 1 | dual-band 2.4 / 5 GHz antenna with an IPEX → SMA pigtail | ESP32-C5 |
| 1 | 868 MHz antenna with an IPEX → SMA pigtail | LoRa, if fitted |
| 1 | microSD card | captures, logs, saved signals |
| 1 | CR2032 coin cell | DS3231 |
| — | thin wire or ribbon, heat-shrink tubing, a small piece of perfboard | the wiring; the IR transmitter on the perfboard |
| 1 | USB-C cable that carries data | flashing and charging |

**Never transmit with a radio that has no antenna fitted.**

### Case

| Qty | Screw (self-tapping) | Where |
|----:|----------------------|-------|
| 12 | M2.5 × 5 | display 4, joystick 4, chassis 4 |
| 14 | M2.5 × 6 | GPS 4, battery shield 4, W5500 2, Sub-GHz bracket 1, nRF24 clips 2, S3 clamp 1 |
| 2 | M2.5 × 4 | PN532 |
| 2 | M2.5 × 8 | handle |
| 4 | M2.5 × 10, countersunk | cover, shoulders and above the waist |
| 4 | M2 × 4, head no wider than 3.6 mm | ESP32-C5 |
| 3 | M2 × 6 | DS3231 |
| 2 | M2 × 8 | cover, bottom |

Forty-three screws in all. Some lengths are upper limits: read [Screws](hardware/case.md#screws) before
replacing one with a longer one.

Also: glue for plastic, and filament in two colours. In PLA count at most 120 g for the body, 32 g for
the side panels and the inlays and 3 g for the eyes, plus what your printer purges at the colour changes.

### Tools

Soldering iron, multimeter, small screwdrivers, a 3D printer with a bed of at least 180 × 180 mm.

## 2. Print the case

All the parts are in one file, `Mantis.3mf`, already oriented and without supports. Print the chassis
first: it is small, and it tells you whether the screw holes suit your printer. Settings and colours:
[Case 3D](hardware/case.md#printing). The 3D files are for personal, non-commercial use:
[license](hardware/case.md#license).

## 3. Flash the two boards

Flash the boards **before** wiring them, each with its own USB cable and nothing else connected.

- **From the browser** — with the Web Flasher at [smartilab.it/firmware](https://smartilab.it/firmware/#mantis): choose
  the board, connect the cable, install; the C5 first, then the S3. Nothing to set up on the PC. Step by
  step: [Install from the browser](install.md). Later versions install from the device itself, over
  Wi-Fi or the cable (System → Updates, see [update](tools/update.md)).
- **From the source** — with PlatformIO, one environment per board:

```sh
pio run -e esp32s3_nano -t upload --upload-port <S3 port>
pio run -e esp32c5 -t upload --upload-port <C5 port>
```

Details, and what to do if the upload does not start: [Building and flashing](building.md).

## 4. Wire and test one module at a time

The [wiring map](hardware/wiring.md) has the full diagram, the plan of the
[shared pins](hardware/wiring.md#shared-pins) and a table for every module, pin by pin. Add
one module, test it, then go on to the next: a fault is then always in the last thing you wired. The
commands are typed in the [serial console](cli.md) of the board named in the table.

| Step | Wire | Test on | Command | Good when |
|-----:|------|---------|---------|-----------|
| 1 | [Display and touch](hardware/wiring.md#display-28-ili9341--touch-xpt2046) | S3 | `lcd` | the menu is on the screen |
| 2 | [microSD](hardware/wiring.md#microsd-on-the-display-module) | S3 | `sd probe` | the card answers |
| 3 | [Joystick](hardware/wiring.md#5-way-joystick) | S3 | — | the highlight moves in the menu |
| 4 | [DS3231](hardware/wiring.md#rtc-ds3231) | S3 | `i2c` | it finds 0x68 |
| 5 | [PN532](hardware/wiring.md#nfc-pn532-v3) | S3 | `i2c` | it finds 0x24 |
| 6 | [GPS](hardware/wiring.md#gps-neo-6m) | S3 | `gps` | data arrive; the position needs open sky |
| 7 | [IR receiver](hardware/wiring.md#ir-receiver) and [transmitter](hardware/wiring.md#ir-transmitter) | S3 | `ir` | it reacts to any remote |
| 8 | [Power](hardware/wiring.md#power), [ON/OFF button](hardware/wiring.md#onoff-button) and [battery sense](hardware/wiring.md#battery-sense) | S3 | `battery` | the button turns both boards on and off, the command shows the voltage of the cells |
| 9 | [Link between the boards](hardware/wiring.md#link-between-the-boards) | S3 | `link` | the C5 answers |
| 10 | [W5500](hardware/wiring.md#w5500-ethernet) | C5 | `eth` | the link comes up with a cable in |
| 11 | [nRF24](hardware/wiring.md#nrf24l01-palna) | C5 | `nrf24 probe` | every read-back is good |
| 12 | [CC1101](hardware/wiring.md#cc1101-433-mhz) | C5 | `subghz probe` | every read-back is good |

> [!WARNING]
> **Before step 8.** Check the polarity of both cells against the marks of the shield: a cell put in
> backwards can destroy the shield and catch fire. The two cells are in parallel, so bring both to the
> same charge before fitting them together. Measure the 5 V with the multimeter before connecting the
> boards, and **never join the 3.3 V of the S3 to the 3.3 V of the C5**.

## 5. Assemble

Follow the order of [Assembly](hardware/case.md#assembly): shell, front, chassis, radios, cover, closing.
Glue the two side panels **before** screwing the chassis. Leave enough wire between the shell and the
cover to lay the cover aside: the S3, the W5500, the NFC, the clock and the battery are on the cover, the
rest is on the shell.

## 6. Final check

1. Multimeter first, as in [Checks](hardware/wiring.md#checks).
2. Short press on the button: the splash screen, then the menu, with the battery level in the status bar.
3. Run the commands of step 4 once more, with the case closed.
4. Read [Responsible use](responsible-use.md). Mantis mostly listens; the tools that transmit are only
   for networks and devices that you own or are authorized to test.

Then start from the [list of the tools](tools/README.md). Something does not work, or you built one?
Open an issue on GitHub. The project page [smartilab.it/mantis](https://smartilab.it/mantis/) gathers
everything — the source, the 3D model and a ready-made device to order.
