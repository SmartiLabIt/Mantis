// Mantis - tool "flipper": detect Flipper Zero devices from their Bluetooth LE advertisement.
//
// A Flipper Zero advertises over Bluetooth LE with the name "Flipper <name>". This tool reads the
// devices the BLE scanner (blescan) has found and lists the Flippers among them, with their signal,
// so a Flipper in range is easy to spot and, by signal, to walk toward. Passive: it listens through
// the BLE scanner and never transmits. The name recognition is in lib/MantisCore (mantis_flipper),
// with host tests. Guide: docs/tools/flipper.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_flipper.h"

namespace mantis::flipper {

struct Unit {
    uint8_t addr[6];
    uint8_t addrType;
    char name[24];      // the unit name (after the "Flipper" prefix); empty if none
    int8_t rssi;
    uint32_t presentMs;  // how long it has been around (first heard to last heard)
    uint32_t heard;
};

void start();            // start the BLE scanner and watch
void stop();
bool running();

int refresh();           // rebuild the list from the BLE scanner, return the number of Flippers
int count();
const Unit& unit(int i);

}  // namespace mantis::flipper
