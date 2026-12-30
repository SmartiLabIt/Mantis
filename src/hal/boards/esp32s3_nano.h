// Mantis - board profile: ESP32-S3 "Nano" N16R8.
//
// 16 MB of flash, 8 MB of octal PSRAM inside the chip (ESP32-S3R8), USB-C on the USB of the chip,
// u.FL connector for an external antenna, 29 GPIO on the headers.
// Guide, pinout and wiring: docs/boards/esp32s3-nano.md
//
// External parts are assigned as each one is wired and tested on the bench: until then their
// pins stay kNoPin and the matching capability is off.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include "../board_def.h"

namespace mantis::hal::boards {

inline constexpr int8_t kEsp32s3NanoReserved[] = {
    19, 20,                       // USB D- / D+: the console
    26, 27, 28, 29, 30, 31, 32,   // SPI flash
    33, 34, 35, 36, 37,           // octal PSRAM
};

inline constexpr BoardDef kEsp32s3Nano = {
    "esp32s3_nano",
    "ESP32-S3 Nano (N16R8)",
    Chip::Esp32S3,
    CapWifi24 | CapBle | CapUsbNative | CapExtAntenna,
    {kNoPin, false},                           // status LED
    {41, 42},                                  // I2C SDA, SCL: DS3231 real-time clock, sensors
    // 5-way joystick, active-low to GND via COM: UP 38, DOWN 39, LEFT 46, centre click (OK) on GPIO 0
    // (BOOT), RIGHT on GPIO 16. Order is {up, down, ok, back, activeLow, right}: back = left = 46.
    // GPIO 16 was the touch T_IRQ, which the firmware never read (the touch is polled over SPI): its wire
    // is off the pin, so a touch cannot read as RIGHT. Before, RIGHT and OK were joined on GPIO 0.
    {38, 39, 0, 46, true, 16},
    // Battery: one Li-ion cell (or cells in parallel), two 100k resistors, half at GPIO 1.
    // Two cells in series reach 8.4 V: use 300k + 100k and {1, 4.0f, 2}, never two 100k.
    {1, 2.0f, 1},
    // Display: 2.8" SPI module, ILI9341 240x320, on the primary SPI bus with its touch.
    // Its SDO (MISO) pin may be wired to 13 too: then the console can read the panel (lcd id).
    {Panel::Ili9341, 240, 320, {SpiHost::Primary, 12, 11, 13}, 10, 14, 21, 48, 40000000},
    // Touch: XPT2046 of the same module, sharing the display bus (MISO 13 = T_DO). T_IRQ is not wired:
    // the touch is polled over SPI, and GPIO 16 carries the joystick's RIGHT.
    {TouchController::Xpt2046, 15, kNoPin, 2500000},
    // SD card slot of the same module, on the secondary SPI bus, alone.
    {{SpiHost::Secondary, 7, 6, 5}, 17, 20000000},
    // Ethernet: W5500 is moving to the C5. On the S3 its CS/INT pins (2/4) now carry the link and
    // its ex-RST (GPIO 8) is the GPS TX, so the S3 W5500 is dismantled: reset is kNoPin.
    {EthPhy::W5500, {SpiHost::Secondary, 7, 6, 5}, 2, 4, kNoPin, 20000000},
    // GPS: u-blox NEO-6M on a UART. rx = GPIO 18 (<- module TX). tx = GPIO 8 (-> module RX), so the
    // S3 can send UBX power-save commands and sleep the module; 9600 baud. GPIO 8 is the freed
    // ex-W5500 RST: digital, not a strapping pin, not ADC. Wire S3 GPIO 8 -> GPS RX.
    {18, 8, 9600},
    // nRF24L01+: the radio is on the C5, not the S3. These pins are nominal, only to turn CapNrf24 on
    // so the UI shows the nrf24/mousejack tools here; they proxy to the C5 over the link and never
    // drive SPI on the S3 (the driver is skipped when the C5 is available, like the Ethernet tools).
    {{SpiHost::Secondary, kNoPin, kNoPin, kNoPin}, 3, 4, kNoPin},
    // CC1101 sub-GHz: the radio is on the C5, not the S3. These pins are nominal, only to turn CapSubghz
    // on so the UI shows the Sub-GHz tools here; they proxy to the C5 over the link and never drive SPI on
    // the S3 (the driver is skipped when the C5 is available, like the nRF24 and Ethernet tools).
    {{SpiHost::Secondary, kNoPin, kNoPin, kNoPin}, 4, 26, kNoPin},
    // LoRa SX1262: the radio is on the C5, not the S3. NSS is a nominal pin, only to turn CapLora on so
    // the UI shows the LoRa tool here; it proxies to the C5 over the link and never drives SPI on the S3
    // (the driver is skipped when the C5 is available, like the nRF24, Sub-GHz and Ethernet tools).
    {{SpiHost::Secondary, kNoPin, kNoPin, kNoPin}, 4, kNoPin, kNoPin, kNoPin, kNoPin},
    // PN532 NFC on the shared I2C bus (address 0x24), found at run time. IRQ on GPIO 40 (free,
    // exposed, not strapping): the reader pulls it low when a tag/result is ready, so no polling.
    // RSTPDN on GPIO 45: pulsed to hard-reset the chip at boot, so emulation never leaves it stuck
    // (no reset of its own over I2C). Wire it; until then it is a harmless pulse on a free pin.
    {40, 45},
    // Infrared: a 3-pin 38 kHz demodulating IR receiver OUT on GPIO 3, a 940 nm IR LED on GPIO 47 via a
    // 2N2222 transistor (GPIO 47 -> 1k base, 10k base-to-GND; 5 V -> 47R -> LED -> collector, emitter to
    // GND) so the LED runs off 5 V for ~10 m range. GPIO 47 is the free header pin next to 46 (which the
    // Nano does not break out); it is a plain output, not strapping. The RX GPIO 3 idles high (JTAG-sel
    // strap, harmless) and the TX is driven only after boot. CapInfrared turns on from these pins.
    {3, 47},
    // Inter-board link to the C5 on UART2: TX 4 -> C5 RX, RX 2 <- C5 TX, common GND. S3 is master.
    // UART2 because the GPS already holds UART1. Pins 2/4 are the ex-W5500 pins (43/44 are the U0 UART,
    // not on the Nano headers). resetPeer = GPIO 9 -> C5 EN/RST: the S3 resets the C5 (C5-first
    // restart) and wakes it from deep sleep when the S3 leaves stand-by. Wire GPIO 9 -> C5 EN through 330 ohm
    // (TX and RX take 1k): the LoRa RESET shares EN and adds its pull-up, and 1k left EN above the reset
    // threshold. Checked on the bench 2026-12-22: `link wake` restarts the C5 from deep sleep and running.
    {4, 2, 115200, true, 2, 9},
    // Wi-Fi transmit power capped at 17 dBm (68 x 0.25). Measured on the wired unit (2026-12-22) with a
    // bare access-point sketch and the C5 as the receiver: at 19.5 dBm the access point was on the air
    // about 30 % of the time, and with the whole firmware running never; at 17 dBm and below 100 %, also
    // with the backlight, the PN532 and the buses on. Reception was fine all along. Why the top step
    // fails here (3V3 sag on the transmit peaks, or the antenna) is not measured yet.
    {68},
    {0},  // bus pads: the chip default
    kEsp32s3NanoReserved,
    sizeof(kEsp32s3NanoReserved),
};

}  // namespace mantis::hal::boards
