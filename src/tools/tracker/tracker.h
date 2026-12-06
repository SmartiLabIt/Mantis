// Mantis - tool "tracker": watch for Bluetooth trackers that may be travelling with you.
//
// It reads the trackers the BLE scanner (blescan) has found - AirTag and Apple Find My, Samsung
// SmartTag, Tile, Chipolo, Google Find My - and rates each one: nearby, lingering, or possibly
// following (away from its owner and present for a long time). Passive: it listens through the BLE
// scanner and never transmits. The rating is in lib/MantisCore (mantis_tracker), with host tests.
// Guide: docs/tools/tracker.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_tracker.h"

namespace mantis::tracker {

struct Entry {
    uint8_t addr[6];
    uint8_t addrType;
    char name[24];
    const char* family;   // tracker family, e.g. "Apple Find My"
    bool separated;       // away from its owner
    int8_t rssi;
    Level level;
    uint32_t presentMs;   // how long it has been around (first heard to last heard)
    uint32_t heard;
};

void start();            // start the BLE scanner and watch
void stop();
bool running();

int refresh();           // rebuild the list from the BLE scanner, return the number of trackers
int count();             // trackers in the list now
int concernCount();      // lingering or following
const Entry& entry(int i);

}  // namespace mantis::tracker
