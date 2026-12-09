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
    {kNoPin, kNoPin, kNoPin, kNoPin, true},    // buttons: touch only for now
    // Battery: one Li-ion cell (or cells in parallel), two 100k resistors, half at GPIO 1.
    // Two cells in series reach 8.4 V: use 300k + 100k and {1, 4.0f, 2}, never two 100k.
    {1, 2.0f, 1},
    // Display: 2.8" SPI module, ILI9341 240x320, on the primary SPI bus with its touch.
    // Its SDO (MISO) pin may be wired to 13 too: then the console can read the panel (lcd id).
    {Panel::Ili9341, 240, 320, {SpiHost::Primary, 12, 11, 13}, 10, 14, 21, 48, 40000000},
    // Touch: XPT2046 of the same module, sharing the display bus (MISO 13 = T_DO).
    {TouchController::Xpt2046, 15, 16, 2500000},
    // SD card slot of the same module, on the secondary SPI bus, alone.
    {{SpiHost::Secondary, 7, 6, 5}, 17, 20000000},
    // Ethernet: W5500, on the SD's secondary SPI bus (SCK 7, MOSI 6, MISO 5) with its own
    // chip-select 2, interrupt 4 and reset 8. SPI at 20 MHz, as the SD on the same wiring.
    {EthPhy::W5500, {SpiHost::Secondary, 7, 6, 5}, 2, 4, 8, 20000000},
    // GPS: u-blox NEO-6M on a UART. rx = GPIO 18 (<- module TX); read-only, so tx is kNoPin (the
    // module's RX stays unwired); 9600 baud. GPIO 18 is free and not a strapping pin.
    {18, kNoPin, 9600},
    // nRF24L01+: SPI, pins assigned when wired. Planned on the C5, not the S3 (both S3 buses taken).
    {{SpiHost::Secondary, kNoPin, kNoPin, kNoPin}, kNoPin, kNoPin, kNoPin},
    // Inter-board link to the C5 on UART2: TX 4 -> C5 RX, RX 2 <- C5 TX, common GND. S3 is master.
    // UART2 because the GPS already holds UART1. Pins 2/4 are the ex-W5500 pins (43/44 are the U0 UART,
    // not on the Nano headers). Provisional.
    {4, 2, 115200, true, 2},
    kEsp32s3NanoReserved,
    sizeof(kEsp32s3NanoReserved),
};

}  // namespace mantis::hal::boards
