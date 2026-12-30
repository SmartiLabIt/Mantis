// Mantis - tool "ethernet": wired network through a W5500 on the SPI bus.
//
// The W5500 is a wired Ethernet controller on an SPI bus (on the Nano, the SD card's bus with its
// own chip-select). The Arduino ETH class brings it up through the ESP-IDF esp_eth driver, so the
// interface is a real lwIP network interface: DHCP gives it an address, and ordinary sockets work
// over the wire. This tool brings the interface up and reports the link info it was given.
//
// Guide: docs/tools/ethernet.md. Pins: the board profile (hal::board().ethernet).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::ethernet {

// The state of the wired interface and the link info it was given.
struct Link {
    bool started = false;    // the driver is up
    bool linkUp = false;     // a cable is in and the link is up
    bool hasIp = false;      // DHCP (or a static address) gave an address
    uint8_t ip[4] = {0, 0, 0, 0};
    uint8_t gw[4] = {0, 0, 0, 0};
    uint8_t mask[4] = {0, 0, 0, 0};
    uint8_t dns[4] = {0, 0, 0, 0};
    uint16_t speedMbps = 0;  // 10 or 100
    bool fullDuplex = false;
    char mac[18] = "";
};

// Bring the W5500 up (install the driver, wait for the link and a DHCP address). Blocks a few
// seconds; writes a short result into `status`. Returns true if the controller was found and the
// driver started (even if no cable is in yet).
bool up(char* status, size_t statusSize);
// The first half of up(): starts the driver and returns at once, without waiting for the link or DHCP
// (the C5 waits in its link loop, which must not block). Local only. false, with the reason, if the
// W5500 cannot be started.
bool upBegin(char* status, size_t statusSize);
// What the result of a wired job on the C5 means, for the screens (link::EthJobResult).
const char* jobText(uint8_t result);
void down();            // stop the interface
bool started();
// Whether the W5500 answers on SPI, for the Diagnostics screen: true while the interface is up (the
// driver talks to it); otherwise its VERSIONR register is read with the chip let out of reset for a
// moment, and it goes back to reset after. Local only, where the W5500 is (the C5). Call it only when
// no radio holds the shared SPI bus.
bool chipResponds();
void refresh();         // re-read the link state into link()
const Link& link();

}  // namespace mantis::ethernet
