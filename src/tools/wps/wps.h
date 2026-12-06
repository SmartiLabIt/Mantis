// Mantis - tool "wps": list the access points that leave Wi-Fi Protected Setup (WPS) on.
//
// WPS, above all its PIN method, is a known weak point: it is worth knowing which access points
// around you advertise it. This is a filtered view of the Wi-Fi scanner (which already reads the
// WPS flag from the beacons); it is passive and never transmits. Guide: docs/tools/wps.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::wps {

struct Ap {
    uint8_t bssid[6];
    char ssid[33];
    uint8_t channel;
    int8_t rssi;
    uint8_t auth;
};

void start();            // start the Wi-Fi scanner and watch
void stop();
bool running();

int refresh();           // rebuild the list from the scanner (WPS on, heard recently)
int count();
const Ap& at(int i);

}  // namespace mantis::wps
