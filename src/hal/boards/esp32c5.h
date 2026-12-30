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
    {kNoPin, kNoPin, kNoPin, kNoPin, true, kNoPin},                        // buttons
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
    // nRF24L01+: shares the W5500's SPI bus (SCK 9, MOSI 8, MISO 1) with its own chip-select. CE 3,
    // CSN 4; IRQ not wired (the nrf24 and mousejack tools poll). CSN 4 is free; CE 3 is a strapping
    // pin but only affects the unused SDIO sampling edge, so any level at reset is fine. The C5 has
    // ONE SPI host (FSPI): the W5500 and the nRF24 can't both own it, so the Ethernet and the nRF24
    // tools are mutually exclusive on the bus (one frees the host before the other takes it).
    {{SpiHost::Primary, 9, 8, 1}, 3, 4, kNoPin},  // nRF24: SCK9 MOSI8 MISO1 (shared W5500), CE3 CSN4, IRQ poll
    // CC1101 sub-GHz: shares the FSPI bus (SCK 9, MOSI 8, MISO 1) with the W5500 and the nRF24, with its
    // own CSN 7 (add a 10k pull-up to 3V3 so it stays deselected while the pin is undefined at boot) and
    // GDO0 26 (the async OOK data line). GDO2 unused (kNoPin). One owner at a time on the single SPI host.
    // CSN 7 / GDO0 26 are strapping pins, but like the nRF24's CE/IRQ they only set the unused SDIO
    // sampling at reset, so any level at boot is fine for a chip-select / data line.
    {{SpiHost::Primary, 9, 8, 1}, 7, 26, kNoPin},  // CC1101: shared bus, CSN 7, GDO0 26, GDO2 none
    // LoRa SX1262 (Waveshare Core1262-868M): shares the FSPI bus (SCK 9, MOSI 8, MISO 1) with the W5500,
    // the nRF24 and the CC1101, with its own NSS 27. BUSY 2 (a module output - wait for it low before each
    // command), DIO1 25 (the interrupt line). RXEN 28 drives the antenna RF switch to the RX path; the TX
    // path is driven by the SX1262's own DIO2, bridged to the module's TXEN, so only RXEN needs a GPIO.
    // NRESET is tied to the board EN (the module resets with the C5), so there is no reset pin (kNoPin).
    // NSS 27 also drives the onboard WS2812 (through R3, a 0 ohm jumper): the LED's data input is high-Z
    // and does not load the chip-select, so R3 stays - at most the LED flickers during SPI. RXEN sits on
    // 28 (= BOOT) on purpose: it is a C5-driven output, high-Z/low at reset and so safe, whereas a module
    // output like BUSY on 28 could hold the board in download mode at boot. One owner at a time on the
    // single SPI host (like the W5500 / nRF24 / CC1101).
    {{SpiHost::Primary, 9, 8, 1}, 27, 2, 25, 28, kNoPin},  // LoRa: shared bus, NSS 27, BUSY 2, DIO1 25, RXEN 28, reset=EN
    {kNoPin, kNoPin},  // NFC: none on the C5 (the PN532 is on the S3's I2C bus)
    {kNoPin, kNoPin},  // Infrared: none on the C5 (the IR parts are on the S3)
    // link to the S3 on UART1 (free here, no GPS): TX 24 -> S3 RX, RX 23 <- S3 TX. Slave: resetPeer
    // is kNoPin (the master, not the slave, drives the EN line; the S3's GPIO 9 goes to this board's EN).
    {24, 23, 115200, false, 1, kNoPin},
    {0},  // Wi-Fi: full transmit power (the chip default)
    // The shared SPI bus (W5500, nRF24, CC1101, SX1262) at drive CAP_1: at the chip default (CAP_2) the
    // W5500 read about 2 % of its registers wrong on these wires (313-316 right of 320, every time), so
    // received frames were dropped and DHCP never answered; at CAP_1 and CAP_0, 640 right of 640.
    {2},
    nullptr,
    0,
};

}  // namespace mantis::hal::boards
