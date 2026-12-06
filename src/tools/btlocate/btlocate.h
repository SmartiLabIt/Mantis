// Mantis - tool "btlocate": find one Bluetooth device by its signal, receive only.
//
// The Bluetooth equivalent of the Wi-Fi Locate tool: lock onto one BLE address (a tracker you want
// to find) and show its signal on a large meter, so you can walk toward it. It follows the address
// through the BLE scanner's raw-advertisement hook. Passive. Command: btlocate.
// Guide: docs/tools/btlocate.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::btlocate {

void start(const uint8_t* addr, const char* label);  // lock onto an address and watch its signal
void stop();
bool running();
void poll();                     // called every turn of the main loop (smooths the signal)

int8_t rssi();                   // smoothed signal, 0 when not heard yet
int8_t best();                   // strongest (closest) seen
bool heard();                    // heard in the last ~1.5 s
const char* label();             // what we are following
const uint8_t* addr();

}  // namespace mantis::btlocate
