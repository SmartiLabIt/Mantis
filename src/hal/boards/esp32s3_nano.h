// Mantis - board profile: ESP32-S3 "Nano" N16R8.
//
// 16 MB of flash, 8 MB of octal PSRAM inside the chip (ESP32-S3R8), USB-C on the USB of the chip,
// u.FL connector for an external antenna. Guide and pinout: docs/boards/esp32s3-nano.md
//
// The external parts are assigned step by step, as each one is wired and tested on the bench:
// until then their pins stay kNoPin and the matching capability is off.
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
    {kNoPin, false},                   // status LED
    {kNoPin, kNoPin},                  // I2C: RTC, EEPROM, sensors
    {kNoPin, kNoPin, kNoPin, true},    // buttons UP, DOWN, OK
    {kNoPin, 2.0f},                    // battery voltage
    kEsp32s3NanoReserved,
    sizeof(kEsp32s3NanoReserved),
};

}  // namespace mantis::hal::boards
