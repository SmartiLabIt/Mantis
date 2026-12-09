// Mantis - locate one access point by its signal: lock on its channel, measure how strong it is,
// and show it, so you can walk toward it ("hotter / colder"). Passive.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::locate {

// Starts locating the access point `bssid` on `channel`; `ssid` is kept for the display.
void start(const uint8_t* bssid, uint8_t channel, const char* ssid);
void stop();
bool running();
void poll();

// Remote mode: the C5 holds the radio and streams RSSI over the link; startRemote() sets the target
// without touching the radio and ingest() feeds one sample, which poll() smooths like a local one.
void startRemote(const uint8_t* bssid, uint8_t channel, const char* ssid);
void ingest(int8_t rssi, bool heard);

int8_t rssi();              // smoothed signal, 0 before anything is heard
int8_t best();              // the strongest seen (closest you got)
bool heard();               // heard in the last second
uint32_t lastHeardMs();
const char* ssid();
const uint8_t* bssid();
uint8_t channel();

}  // namespace mantis::locate
