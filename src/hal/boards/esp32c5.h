// Mantis - board profile: ESP32-C5 "mini" boards.
//
// One RISC-V core, dual-band Wi-Fi 6 (2.4 GHz and 5 GHz), Bluetooth LE 5. This profile builds and
// runs the core of Mantis; the pins of the external parts and the list of reserved pins are
// filled in when the board is on the bench. Guide: docs/boards/esp32c5.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include "../board_def.h"

namespace mantis::hal::boards {

inline constexpr BoardDef kEsp32c5 = {
    "esp32c5",
    "ESP32-C5",
    Chip::Esp32C5,
    CapWifi24 | CapWifi5 | CapBle | CapUsbNative,
    {kNoPin, false},                                                       // status LED
    {kNoPin, kNoPin},                                                      // I2C
    {kNoPin, kNoPin, kNoPin, kNoPin, true},                                // buttons
    {kNoPin, 2.0f, 1},                                                     // battery voltage
    {Panel::None, 0, 0, {SpiHost::Primary, kNoPin, kNoPin, kNoPin}, kNoPin, kNoPin, kNoPin, kNoPin, 0},
    {TouchController::None, kNoPin, kNoPin, 0},
    {{SpiHost::Primary, kNoPin, kNoPin, kNoPin}, kNoPin, 0},
    {EthPhy::None, {SpiHost::Primary, kNoPin, kNoPin, kNoPin}, kNoPin, kNoPin, kNoPin, 0},
    {kNoPin, kNoPin, 9600},                                                // GPS: pins set when wired
    {{SpiHost::Primary, kNoPin, kNoPin, kNoPin}, kNoPin, kNoPin, kNoPin},   // nRF24: pins set when wired
    // link to the S3 on UART1 (free here, no GPS): TX 24 -> S3 RX, RX 23 <- S3 TX. Slave: resetPeer
    // is kNoPin (the master, not the slave, drives the EN line; the S3's GPIO 9 goes to this board's EN).
    {24, 23, 115200, false, 1, kNoPin},
    nullptr,
    0,
};

}  // namespace mantis::hal::boards
