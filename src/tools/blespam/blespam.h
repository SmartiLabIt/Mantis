// Mantis - tool "blespam": detect Bluetooth LE advertisement spam floods.
//
// It reads the devices the BLE scanner (blescan) has found and counts, per vendor family (Apple,
// Microsoft, Samsung, Google), how many distinct advertisers are around now. A spam tool cycles
// through many random addresses, so a high count in one family is a flood. Passive: it listens
// through the BLE scanner and never transmits. The classification and the levels are in
// lib/MantisCore (mantis_blespam), with host tests. Guide: docs/tools/blespam.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include "mantis_blespam.h"

namespace mantis::blespam {

void start();            // start the BLE scanner and watch
void stop();
bool running();

int refresh();           // recompute the per-family counts; returns the worst severity (0..2)

int kinds();             // number of vendor families tracked
Kind kindAt(int i);
int countFor(Kind k);    // distinct advertisers of that family heard recently
Level levelFor(Kind k);

}  // namespace mantis::blespam
