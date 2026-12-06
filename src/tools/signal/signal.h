// Mantis - tool "signal": the signal (RSSI) of one access point over time.
//
// It locks on the access point's channel (receive only, like Locate) and samples its signal at a
// steady rate into a ring buffer, which the screen draws as a line. Use it to watch whether a
// signal is steady, drifting or fading. The buffer and its statistics are in lib/MantisCore
// (mantis_signal), with host tests. Guide: docs/tools/signal.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_signal.h"

namespace mantis::signal {

void start(const uint8_t* bssid, uint8_t channel, const char* ssid);
void stop();
bool running();
void poll();                     // called every turn of the main loop (samples the signal)

bool heard();                    // heard in the last ~1.5 s
const char* ssid();
const uint8_t* bssid();
uint8_t channel();
const Track& track();

}  // namespace mantis::signal
