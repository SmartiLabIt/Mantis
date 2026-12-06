// Mantis - tool "beacon": decode the iBeacon and Eddystone beacons around.
//
// It watches through the BLE scanner (blescan) and decodes the advertisements that are iBeacon or
// Eddystone frames, keeping one record per address: the UUID, major and minor of an iBeacon; the
// URL or the namespace/instance of an Eddystone. Passive. The decoding is in lib/MantisCore
// (mantis_beacon), with host tests. Guide: docs/tools/beacon.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_beacon.h"

namespace mantis::beacon {

struct Sighting {
    uint8_t addr[6];
    int8_t rssi;
    Beacon beacon;
    uint32_t lastSeenMs;
};

void start();            // start the BLE scanner and observe the advertisements
void stop();
bool running();

void clear();
int count();
const Sighting& at(int i);

}  // namespace mantis::beacon
