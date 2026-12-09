// Mantis - tool "hidden": reveal the names of hidden Wi-Fi networks.
//
// It listens (receive only) for the management frames that carry an access point's SSID in the clear
// - probe responses and (re)association requests - and matches them to the access points that beacon
// with an empty SSID (hidden). A hidden network's name shows the moment a device probes it or joins
// it. The parsing is in lib/MantisCore (mantis_hidden), with host tests. Guide: docs/tools/hidden.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_hidden.h"

namespace mantis::hidden {

void start();                    // take the radio and listen, hopping over the channels
void startOn(uint8_t channel);   // listen on one channel
void stop();
bool running();
bool hopping();
uint8_t channel();
void poll();                     // called every turn of the main loop

void clear();
// Adds a hidden AP from the C5 (sent over the link), and fills its name if the C5 revealed it.
void ingest(const uint8_t bssid[6], uint8_t channel, const char* ssid, bool revealed);
int count();                     // hidden access points found
int revealedCount();             // those whose name was revealed
const Networks::Ap& at(int i);

}  // namespace mantis::hidden
