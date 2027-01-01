[Home](../../README.md) · [Documentation](../README.md)

# Hardware modules

The modules of Mantis, what each one is for and where its wiring is. A part that is missing only
leaves its tools out: the rest works.

All the modules below run at 3.3 V logic, the level of the ESP32, unless noted. **Never connect
a 5 V signal directly to an ESP32 pin**: use a level converter.

The complete wiring of both boards — the full diagram, the power path and every module pin by pin —
is in the [wiring map](wiring.md). The 3D-printed enclosure that holds it is described in
[Case 3D](case.md). To build one, start from the complete list of the parts in
[Build your own](../build-your-own.md). The shop page each part was bought from is
[at the end of this page](#hardware-used-in-the-reference-build).

## Core of the device

| Module | Role in Mantis | Bus | Status |
|--------|----------------|-----|--------|
| 2.8" TFT, 240 × 320, ILI9341, with XPT2046 touch and SD slot | Main screen, touch input; the SD slot stores captures and logs | SPI | **Supported**: [wiring](display-2.8-spi.md) |
| 5-way joystick | Navigation also with gloves or without touch | GPIO | **Supported**: [wiring](wiring.md#5-way-joystick) |
| V8 battery shield for two 18650 cells in parallel (protection, 5 V boost, charging), momentary 8 × 8 mm ON/OFF button on its K1 key, one SS34 diode per board | Power from a battery; a USB cable on one board does not feed the others | - | [Guide](battery.md), [power path](wiring.md#power) |
| Resistor divider on the battery (2 × 100 kΩ to GPIO 1) | Battery level in the status bar | ADC | **Supported**: [wiring](battery.md) |

## Time and memory

| Module | Role in Mantis | Bus | Status |
|--------|----------------|-----|--------|
| DS3231 real-time clock with backup battery | Correct time in captures and logs, also without network | I2C | **Supported**: [wiring](rtc-ds3231.md) |

## Radio modules

Listed under **Modules** in the menu. Most of the radios go on the C5's FSPI bus (see [the C5 board](../boards/esp32c5.md)).

| Module | Role in Mantis | Bus | Status |
|--------|----------------|-----|--------|
| GPS (u-blox NEO-6M) | Position for wardriving, exact time; power-save over its TX | UART | **Supported** (on the S3): [gps](../tools/gps.md) |
| nRF24L01+ with PA and LNA | 2.4 GHz: spectrum + jammer detection, MouseJack detect/inject, packet capture | SPI | **Supported** (on the C5): [nrf24](../tools/nrf24.md), [mousejack](../tools/mousejack.md) |
| PN532 | NFC: read, dump, edit, clone, write, format, NTAG password, emulate 13.56 MHz tags | I2C | **Supported** (on the S3): [nfc](../tools/nfc.md) |
| 38 kHz IR receiver (3-pin, VS1838B-compatible) + 940 nm LED (via 2N2222 off 5 V) | Learn, replay, save and reload remotes; universal TV power-off | GPIO | **Supported** (on the S3): [ir](../tools/ir.md) |
| W5500 | Wired Ethernet (link, DHCP, host/port/service scan, ARP watch/MITM, LLDP) | SPI | **Supported** (on the C5): [ethernet](../tools/ethernet.md) |
| CC1101 | Sub-GHz (433 MHz): capture, scan and replay your own fixed-code remotes (OOK) | SPI | Wired and working (on the C5): [wiring](wiring.md#cc1101-433-mhz); driven from the S3's screen: [subghz](../tools/subghz.md) |
| SX1262 (Core1262-868M) | LoRa (868 MHz): activity monitor, packet sniffer, network scanner, band waterfall, GPS logger, Mantis-to-Mantis messaging, range test and beacon, Meshtastic and MeshCore nodes, Reticulum reader and RNode | SPI | Wired and working (on the C5): [wiring](wiring.md#lora-core1262-868m); driven from the S3's screen: [lora](../tools/lora.md) |

## Hardware used in the reference build

The page each part of the reference build was bought from. Listings change: check each one against
[the list of the parts](../build-your-own.md#1-get-the-parts) before ordering.

| Part | Bought from |
|------|-------------|
| ESP32-S3 Nano N16R8 | [AliExpress](https://it.aliexpress.com/item/1005009972833287.html) |
| Waveshare ESP32-C5-WIFI6-KIT | [Amazon](https://www.amazon.it/dp/B0GXVF2MWX) |
| DS3231 real-time clock | [Amazon](https://www.amazon.it/DAOKAI-DS3231-Module-AT24C32-Memory/dp/B0BGXFDVMM) |
| 2.8" TFT display with touch and SD slot | [AliExpress](https://it.aliexpress.com/item/1005008042359126.html) |
| 5-way joystick | [Amazon](https://www.amazon.it/dp/B07QM88HP2) |
| PN532 NFC | [Amazon](https://www.amazon.it/dp/B0FPQPMTGP) |
| Infrared | [Amazon](https://www.amazon.it/dp/B00EFOTJZE) |
| nRF24L01+ with PA and LNA | [Amazon](https://www.amazon.it/NRF24L01-Ricetrasmittente-antenna-compatibile-Arduino/dp/B07Y4ZLPTJ) |
| CC1101 sub-GHz | [Amazon](https://www.amazon.it/dp/B07YX92NMP) |
| SX1262 LoRa (Core1262-868M) | [Amazon](https://www.amazon.it/dp/B09MW6KD6F) |
| W5500 Ethernet | [Amazon](https://www.amazon.it/Hailege-Ethernet-Network-Support-Microcontroller/dp/B0CJY22SWF) |
| GPS (GY-NEO6MV2) | [AliExpress](https://it.aliexpress.com/item/1005006323393609.html) |
| V8 battery shield for two 18650 cells | [AliExpress](https://it.aliexpress.com/item/4001282850260.html) |
| 18650 Li-ion cells | [AliExpress](https://it.aliexpress.com/item/1005007845324846.html) |
| ON/OFF push button | [AliExpress](https://it.aliexpress.com/item/4000888856096.html) |
