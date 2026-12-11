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
    // Ethernet: W5500 on the C5's FSPI. The chip's native FSPI clock is GPIO 6, BUT on this Waveshare
    // board (ESP32-C5-WIFI6-KIT) GPIO 6 is the battery-ADC pin (A5), tied to the LiPo divider with a
    // 100 nF cap to ground - unusable as a clock (this is why SPI failed for hours with SCK on 6).
    // So the SPI runs on free GPIOs through the matrix: SCK 9, MOSI 8, MISO 1, CS 10, INT 0, RST 5.
    // RST is on GPIO 5, not 23: GPIO 23 is the S3 link RX (24 is TX) and must stay for the link.
    // Avoid GPIO 6 (battery), 2/3/7/25/26/27/28 (strapping), 11/12 (CH343 UART), 13/14 (USB),
    // 15 (PSRAM), 23/24 (the S3 link). Keep the clock low on dupont wires (1 MHz).
    {EthPhy::W5500, {SpiHost::Primary, 9, 8, 1}, 10, 0, 5, 1000000},  // SCK9 MOSI8 MISO1 CS10 INT0 RST5
    {kNoPin, kNoPin, 9600},                                                // GPS: pins set when wired
    {{SpiHost::Primary, kNoPin, kNoPin, kNoPin}, kNoPin, kNoPin, kNoPin},   // nRF24: pins set when wired
    // link to the S3 on UART1 (free here, no GPS): TX 24 -> S3 RX, RX 23 <- S3 TX. Slave: resetPeer
    // is kNoPin (the master, not the slave, drives the EN line; the S3's GPIO 9 goes to this board's EN).
    {24, 23, 115200, false, 1, kNoPin},
    nullptr,
    0,
};

}  // namespace mantis::hal::boards
