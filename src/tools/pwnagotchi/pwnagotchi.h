// Mantis - tool "pwnagotchi": detect Pwnagotchi units from their advertisement beacons.
//
// A Pwnagotchi announces itself to other units with beacon frames that carry a custom information
// element (ID 222) holding a JSON object: the unit's name, version and how many WPA handshakes it
// has captured. This tool listens (receive only) for those beacons and lists the units nearby, so
// you know a handshake-hunting device is around. The parsing is in lib/MantisCore
// (mantis_pwnagotchi), with host tests. Guide: docs/tools/pwnagotchi.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_pwnagotchi.h"

namespace mantis::pwnagotchi {

void start();                    // take the radio and listen, hopping over the channels
void startOn(uint8_t channel);   // listen on one channel
void stop();
bool running();
bool hopping();
uint8_t channel();               // the channel in use now
void poll();                     // called every turn of the main loop

void clear();
int count();                     // units heard
const Peers::Peer& peer(int i);
uint32_t advertsSeen();          // advertisement beacons seen since start

// Remote mode: when the C5 holds the radio, it listens there and streams the units it hears over the
// link; this board keeps the list through ingest() and start()/stop() drive the C5.
void ingest(const uint8_t* mac, const char* name, const char* version, uint32_t pwndTot, uint32_t pwndRun,
            uint8_t channel, int8_t rssi);

}  // namespace mantis::pwnagotchi
