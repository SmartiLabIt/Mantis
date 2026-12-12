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
| 38, 39 | Buttons UP / DOWN | *Planned* (not wired; OK moved off 40) |
| 40 | **PN532 NFC** IRQ | PN532 module (pulled low when a result is ready) |
| 41 | I2C **SDA** | DS3231 RTC + its EEPROM, and **PN532 NFC** (0x24) |
| 42 | I2C **SCL** | shared: RTC + PN532 NFC |
| 45 | **PN532 NFC** RST (RSTPDN) | PN532 reset, pulsed at boot (strapping pin, driven only after boot) |
| 3 | **Infrared** RX | 38 kHz IR receiver OUT (strapping pin, input only after boot) |
| 47 | **Infrared** TX | 940 nm LED via a 2N2222 transistor off 5 V (38 kHz carrier; plain output, not strapping) |
| 48 | Display **backlight** (PWM) | TFT backlight; also the board LED `G48` |
| 19, 20 | USB (console) | **Reserved**, not on the headers |
| 26–37 | Flash / octal PSRAM | **Reserved** |

Free on the headers: 0 (BOOT), 38, 39 (reserved for the optional navigation buttons).

The secondary SPI bus (5/6/7) was shared with a W5500 Ethernet controller; the W5500 is moving to
the C5, so on the S3 that controller is dismantled (its ex-CS/INT pins 2/4 now carry the link, its
ex-RST pin 8 is the GPS TX).

## ESP32-C5 — pin assignments

| GPIO | Function | Connects to |
|------|----------|-------------|
| 23 | Link **RX** (UART1) | ← S3 TX (GPIO 4) |
| 24 | Link **TX** (UART1) | → S3 RX (GPIO 2) |
| EN | Reset / wake | ← S3 GPIO 9 |

The C5's own modules — the **W5500 Ethernet** and the **nRF24L01+** — are wired and share its single
FSPI bus (SCK 9, MOSI 8, MISO 1), one at a time; the CC1101 and LoRa (SX1262) will join the same bus
when added. Their pins are in the C5 profile. The C5 has no PSRAM.

| GPIO | Function | Connects to |
|------|----------|-------------|
| 9, 8, 1 | nRF24 / W5500 shared SPI: SCK, MOSI, MISO | the active module |
| 3, 4 | nRF24 CE, CSN | nRF24L01+ (CE 3, CSN 4) |
| 10, 0, 5 | W5500 CS, INT, RST | W5500 Ethernet |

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

## PN532 NFC reader

On the S3's shared I2C bus (set the module's DIP switches to **I2C**), found at run time at address
0x24. See [nfc](../tools/nfc.md).

| PN532 pin | S3 pin | Note |
|-----------|--------|------|
| VCC | 3.3 V | |
| GND | GND | Common |
| SDA | GPIO 41 | Shared I2C (with the RTC and its EEPROM) |
| SCL | GPIO 42 | Shared |
| IRQ | GPIO 40 | Reader pulls it low when a result is ready (no polling) |
| RST (RSTPDN / RSTO) | GPIO 45 | Pulsed low at boot to hard-reset the chip, so emulation never leaves it stuck |

The RST line matters: the PN532 has no reset of its own over I2C, so after emulation (target mode) a
reboot could leave it stuck and unresponsive. GPIO 45 pulses it at boot, so it always comes back.

## Infrared (38 kHz IR receiver + 940 nm LED)

On the S3's GPIOs (no bus). See [ir](../tools/ir.md). The parts here are the LAOMAO IR pair: a **3-pin
38 kHz demodulating receiver** (VS1838B-compatible, 2.7–5.5 V) and a **2-pin 940 nm IR LED** (forward
0.9–1.3 V, 30 mA max).

**Receiver (3 pins, 38 kHz demodulating):**

| Receiver pin | S3 pin | Note |
|--------------|--------|------|
| VCC | 3.3 V | 2.7–5.5 V, so 3.3 V is fine |
| GND | GND | Common |
| OUT | GPIO 3 | Demodulated digital signal (idle high, pulses low on an IR mark) |

The receiver's pin order varies by brand - check the silk/datasheet. If pointing a remote at it does
not light the **SIGNAL** dot on the screen, swap the pins.

**Emitter (940 nm IR LED, 2 pins) — transistor driver:**

Driving the LED straight off the GPIO only reaches about a metre, because a GPIO can source just a few
mA. For usable range the LED runs off **5 V** through a **2N2222** NPN transistor that **GPIO 47** gates
(the Nano does not break out GPIO 46; GPIO 47 is the free pin beside it, and it is not strapping — the
header may print 47 on top and the PSRAM pin 37 on the underside, so use the 47 side). The series
resistor value (**47 Ω**) is unrelated to the pin number:

| From | Through | To |
|------|---------|----|
| 5 V | **47 Ω** | LED anode (+, long leg) |
| LED cathode (−, short leg) | — | 2N2222 **collector** (C) |
| 2N2222 **emitter** (E) | — | GND |
| GPIO 47 | **1 kΩ** | 2N2222 **base** (B) |
| 2N2222 **base** (B) | **10 kΩ** | GND (pull-down) |

```
5V ──[ 47 Ω ]── LED(+ anode) ── LED(− cathode) ──C┐
                                                   2N2222
GPIO 47 ──[ 1 kΩ ]──┬── B                         E┴── GND
                    │
                [ 10 kΩ ]
                    │
                   GND
```

The drive is **non-inverting** (GPIO 47 high = transistor on = LED lit), so the firmware is identical
to a direct hookup — it just modulates the pin at 38 kHz. The 10 kΩ holds the transistor off while the
pin is undefined at boot. The LED pulses hard during a mark (well under the 38 kHz carrier's duty), so
the ~77 mA peak through the 47 Ω is fine for a short-pulse IR LED. Reversed, the LED simply will not
light; it is not damaged. If pointing a remote at the **receiver** does not light the **SIGNAL** dot,
swap the receiver's pins.

## Power and ground

- **5 V**: display module, GPS module. From the battery shield's 5 V output or USB.
- **3.3 V**: the ESP32 boards and the 3.3 V-logic modules (RTC, SD, touch).
- **GND**: common across both boards and every module.
- **Battery**: one Li-ion cell (or cells in parallel), measured through the 2 × 100 kΩ divider on
  S3 GPIO 1. See [battery](battery.md).

## Not yet wired (planned)

W5500 Ethernet and nRF24 on the C5; navigation buttons on the S3 (38/39); CC1101 433 MHz and LoRa
(SX1262). Pins are added to the profiles and to this map as each part is wired and tested. The PN532
NFC reader and the infrared module are now wired (see above).
