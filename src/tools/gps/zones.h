// Mantis - GPS exclusion zones: places where the tools that record a position leave it out (privacy, e.g.
// around home). A zone is a centre, a radius and a name ("Home", "Office"), kept on the device across
// restarts.
//
// Every tool that writes a GPS position uses them: Wardrive logs no access point inside a zone, the LoRa
// Logger writes its rows without a position there. They are set on the GPS screen (Zones), which the
// Wardrive and the Logger open too, or with the console command `gps zone`.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>

namespace mantis::zones {

constexpr int kMax = 4;                    // zones kept
constexpr float kDefaultRadius = 100.0f;   // metres, for "add a zone here"
constexpr size_t kNameMax = 15;            // characters of a zone's name

int count();
void at(int i, double& lat, double& lon, float& radius);
// The zone's name, or "Zone <n>" (1-based) when it has none (a zone set before names existed).
void name(int i, char* out, size_t n);
const char* label(int i);  // the name as set, "" for none

bool add(double lat, double lon, float radius, const char* name);  // false if the list is full
void rename(int i, const char* name);
void remove(int i);
void clear();
int inside(double lat, double lon);              // index of a zone containing the point, or -1
double distanceTo(int i, double lat, double lon);  // metres from the centre of zone i

}  // namespace mantis::zones
