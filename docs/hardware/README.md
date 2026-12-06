# Hardware modules

Mantis grows one part at a time: each module is wired, supported in the firmware and tested on
the bench, then documented here with its wiring. Until then it is listed as *planned*.

All the modules below run at 3.3 V logic, the level of the ESP32, unless noted. **Never connect
a 5 V signal directly to an ESP32 pin**: use the level converter.

## Core of the device

| Module | Role in Mantis | Bus | Status |
|--------|----------------|-----|--------|
| 2.8" TFT, 240 × 320, ILI9341, with XPT2046 touch and SD slot | Main screen, touch input; the SD slot stores captures and logs | SPI | **Supported**: [wiring](display-2.8-spi.md) |
| 2.4" TFT shield, 8-bit parallel, resistive touch without controller, SD slot | Alternative screen | 8-bit parallel | Planned |
| 3.5" TFT shield, 320 × 480, ILI9488 IPS, 8-bit parallel, SD slot | Larger screen | 8-bit parallel | Planned |
| 4 push buttons UP, DOWN, OK, BACK | Navigation also with gloves or without touch | GPIO | Optional, planned |
| Battery shield for two 18650 cells in parallel, 5 V and 3 V outputs, micro USB charging | Power from a battery | - | [Guide](battery.md) |
| Resistor divider on the battery (2 × 100 kΩ to GPIO 1) | Battery level in the status bar | ADC | **Supported**: [wiring](battery.md) |

## Time and memory

| Module | Role in Mantis | Bus | Status |
|--------|----------------|-----|--------|
| DS3231 real-time clock with backup battery | Correct time in captures and logs, also without network | I2C | **Supported**: [wiring](rtc-ds3231.md) |
| AT24C256 EEPROM, 32 KB | - | I2C | Not used: settings live in the flash of the ESP32 (NVS), files on the SD card |
| DS1302 real-time clock | - | 3-wire | Not supported: drifts seconds a day and takes three pins; the DS3231 does better on the I2C bus |

## Radio

| Module | Role in Mantis | Bus | Status |
|--------|----------------|-----|--------|
| nRF24L01+ with PA and LNA | 2.4 GHz spectrum view: activity on each of 126 channels, **receive only** | SPI | Planned |
| GPS module | Position of the networks found (wardriving), exact time | UART | Planned, for the dedicated board |

## Utilities

| Module | Role in Mantis | Bus | Status |
|--------|----------------|-----|--------|
| CD74HC4067 16-channel multiplexer | More analog or digital inputs from one pin | GPIO + ADC | Optional |
| Bidirectional level converter 5 V ↔ 3.3 V | Connecting modules with 5 V logic | - | As needed |

## Sensors (ELEGOO kit)

Optional, for a later "environment" tool: they do not concern the radio functions.

| Module | Measures | Interface |
|--------|----------|-----------|
| GY-68 BMP180 | Air pressure and temperature | I2C |
| DHT11 | Temperature and humidity | 1-wire (own protocol) |
| HC-SR501 | Movement of people (PIR) | Digital |
| HC-SR04 | Distance (ultrasound) | Digital; echo at 5 V: needs the level converter |
| MQ-2 | Gas and smoke | Analog; heater at 5 V |
| Flame, rain, sound, vibration, tilt, light, soil moisture, obstacle, line tracking (TCRT5000) | Presence or level | Digital or analog |
| Traffic-light LED module | Signalling | Digital |

## Planned custom board

When the device is complete, all the parts will move to a single printed circuit board, with a
GPS module. Its schematic and production files will be published in this repository.
