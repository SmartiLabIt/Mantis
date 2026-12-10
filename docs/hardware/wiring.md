# Wiring map

The complete pin-by-pin wiring of the two boards, kept in step with the board profiles
(`src/hal/boards/`). This is the source for the final pictorial schematic.

Mantis is two boards:

- **ESP32-S3 Nano** — the brain: display, touch, SD card, GPS, RTC, battery, and the link master.
- **ESP32-C5** — the Wi-Fi radio (2.4 and 5 GHz): it does the Wi-Fi work and streams results to the
  S3 over the link.

They share a common **GND** and are joined by a UART **link** plus one reset line. Logic is 3.3 V
on both chips; the display and the GPS are powered at **5 V** (their logic lines are 3.3 V-safe on
this module). Never drive an ESP32 pin from a 5 V signal — use a level converter.

## ESP32-S3 Nano — pin assignments

| GPIO | Function | Connects to |
|------|----------|-------------|
| 1 | Battery voltage (ADC1) | Resistor divider, 2 × 100 kΩ to GND, midpoint here |
| 2 | Link **RX** (UART2) | ← C5 TX (GPIO 24) |
| 4 | Link **TX** (UART2) | → C5 RX (GPIO 23) |
| 5 | SD **MISO** (secondary SPI) | SD card module |
| 6 | SD **MOSI** (secondary SPI) | SD card module |
| 7 | SD **SCK** (secondary SPI) | SD card module |
| 8 | GPS **TX** (UART1) | → GPS module **RX** |
| 9 | C5 reset/wake | → C5 **EN** |
| 10 | Display **CS** | TFT module |
| 11 | Display/touch **MOSI** (primary SPI) | TFT + touch |
| 12 | Display/touch **SCK** (primary SPI) | TFT + touch |
| 13 | Display/touch **MISO** (primary SPI) | TFT `SDO` (if wired) + touch `T_DO` |
| 14 | Display **DC** | TFT module |
| 15 | Touch **CS** | XPT2046 |
| 16 | Touch **IRQ** | XPT2046 |
| 17 | SD **CS** | SD card module |
| 18 | GPS **RX** (UART1) | ← GPS module **TX** |
| 21 | Display **RESET** | TFT module |
| 38, 39, 40 | Buttons UP / DOWN / OK | *Planned* (not wired) |
| 41 | I2C **SDA** | DS3231 RTC (and sensors) |
| 42 | I2C **SCL** | DS3231 RTC (and sensors) |
| 48 | Display **backlight** (PWM) | TFT backlight; also the board LED `G48` |
| 19, 20 | USB (console) | **Reserved**, not on the headers |
| 26–37 | Flash / octal PSRAM | **Reserved** |

Free on the headers: 0 (BOOT), 3, 45, 46 (strapping — use with care).

The secondary SPI bus (5/6/7) was shared with a W5500 Ethernet controller; the W5500 is moving to
the C5, so on the S3 that controller is dismantled (its ex-CS/INT pins 2/4 now carry the link, its
ex-RST pin 8 is the GPS TX).

## ESP32-C5 — pin assignments

| GPIO | Function | Connects to |
|------|----------|-------------|
| 23 | Link **RX** (UART1) | ← S3 TX (GPIO 4) |
| 24 | Link **TX** (UART1) | → S3 RX (GPIO 2) |
| EN | Reset / wake | ← S3 GPIO 9 |

The C5's own modules (W5500 Ethernet, nRF24, CC1101, …) are *planned*: their pins are assigned in the
profile when each is wired on the bench. The C5 has no PSRAM.

## Inter-board connections

| From (S3) | To (C5) | Purpose |
|-----------|---------|---------|
| GPIO 4 (TX) | GPIO 23 (RX) | Link, S3 → C5 |
| GPIO 2 (RX) | GPIO 24 (TX) | Link, C5 → S3 |
| GPIO 9 | EN | S3 resets the C5 (C5-first restart) and wakes it from deep sleep |
| GND | GND | Common ground (required for the link) |

The link is UART only, 115200 baud, S3 is master (sends PING, the C5 replies PONG). The EN line is
driven low by the S3 for a moment to reset or wake the C5, otherwise left high-impedance so the C5's
own EN pull-up runs it.

## GPS module (u-blox NEO-6M)

| GPS pin | S3 pin | Note |
|---------|--------|------|
| VCC | 5 V | Shared with the display |
| GND | GND | Common |
| TX | GPIO 18 | GPS → S3 (NMEA, read) |
| RX | GPIO 8 | S3 → GPS (power-save commands) |

With the RX wired, the S3 can put the module into backup mode for stand-by (UBX-RXM-PMREQ) and wake
it again.

## Power and ground

- **5 V**: display module, GPS module. From the battery shield's 5 V output or USB.
- **3.3 V**: the ESP32 boards and the 3.3 V-logic modules (RTC, SD, touch).
- **GND**: common across both boards and every module.
- **Battery**: one Li-ion cell (or cells in parallel), measured through the 2 × 100 kΩ divider on
  S3 GPIO 1. See [battery](battery.md).

## Not yet wired (planned)

W5500 Ethernet and nRF24 on the C5; navigation buttons on the S3 (38/39/40); PN532 NFC, IR
(VS1838B + 940 nm LED), CC1101 433 MHz. Pins are added to the profiles and to this map as each part
is wired and tested.
