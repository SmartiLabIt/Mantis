// Mantis - tool "channels": 2.4 GHz channel congestion map.
//
// It counts the access points the Wi-Fi scanner has found on each 2.4 GHz channel and rates how
// congested each channel is, with the overlap between channels weighed in, to suggest the freest of
// 1, 6 and 11. Passive: a filtered view of the Wi-Fi scanner, it never transmits. The scoring is in
// lib/MantisCore (mantis_channels), with host tests. Guide: docs/tools/channels.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_channels.h"

namespace mantis::channels {

void start();            // start the Wi-Fi scanner and watch
void stop();
bool running();

int refresh();           // rebuild the per-channel counts from the scanner; returns APs counted
uint8_t countOn(int channel);   // access points on a 2.4 GHz channel (1..13)
int score(int channel);         // overlap-weighted congestion of a channel
int best();                     // the freest of channels 1, 6, 11
int maxCount();                 // highest per-channel count (for scaling a bar)
int maxScore();                 // highest channel score (for colouring)

}  // namespace mantis::channels
