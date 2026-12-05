# Hardware modules

Mantis grows one part at a time: each module is wired, supported in the firmware and tested on
the bench, then documented here with its wiring. Until then it is listed as *planned*.

All the modules below run at 3.3 V logic, the level of the ESP32, unless noted. **Never connect
a 5 V signal directly to an ESP32 pin**: use the level converter.

## Core of the device

| Module | Role in Mantis | Bus | Status |
|--------|----------------|-----|--------|
| TFT display 2.4", 2.8", 3.5" (ILI9341, ILI9488 class) with SD slot | Main screen; the SD slot stores captures and logs | SPI or 8-bit parallel, depending on the module | Planned, next step |
| Resistive touch (XPT2046, on the display modules that have it) | Touch input | SPI | Planned |
| 3 push buttons UP, DOWN, OK | Navigation, also without touch | GPIO | Planned |
| LiPo charger and protection, 1 cell or 2 cells | Power from a battery, charged by USB | - | Planned |
| Resistor divider on the battery | Battery level | ADC | Planned |

## Time and memory

| Module | Role in Mantis | Bus | Status |
|--------|----------------|-----|--------|
| DS3231 real-time clock with backup battery | Correct time in captures and logs, also without network | I2C | Planned |
| AT24C256 EEPROM, 32 KB | Settings that survive a full flash erase | I2C | Planned |
| DS1302 real-time clock | Alternative to the DS3231, less precise | 3-wire | Optional |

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
