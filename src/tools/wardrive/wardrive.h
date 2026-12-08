// Mantis - tool "wardrive": log the Wi-Fi access points around, each tagged with the GPS position,
// to a WiGLE CSV on the SD card.
//
// Runs the passive Wi-Fi scanner and, once the GPS has a fix, writes a WigleWifi-1.4 row for every
// new access point (deduped by BSSID for the session). The CSV formatting is in lib/MantisCore
// (mantis_wigle), host-tested; the file goes in /mantis on the card. Needs Wi-Fi, a GPS fix and an SD
// card (CapWifi24 | CapGps | CapSdCard). The screen (wardrive_screen) drives start()/stop() on
// enter/leave. Guide: docs/tools/wardrive.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::wardrive {

void start();          // opens a new CSV on the card, writes the header, starts the Wi-Fi scan
void stop();           // stops the scan, flushes and closes the file
bool running();
void poll();           // scans and logs new access points with the current position; non-blocking

bool fileOpen();       // the CSV is open on the card (false: no card, or it could not be created)
int logged();          // access points written this session
const char* path();    // the CSV file path (empty until started)

// Exclusion zones (a centre and a radius): inside one, access points are not logged. Kept in NVS.
bool inExclusion();    // the current position is inside a zone (logging is paused)
int zoneCount();
void zoneAt(int i, double& lat, double& lon, float& radius);
bool addZone(double lat, double lon, float radius);  // false if the list is full
void clearZones();

// Append the current GPS fix as a point of interest to /mantis/poi.csv. False if no fix or no card.
bool markPoi(const char* label);

}  // namespace mantis::wardrive
