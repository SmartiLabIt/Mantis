// Mantis - honeypot: a decoy access point with Mantis's own name that logs the devices which try
// to connect to it. It does not copy another network's name and serves no page: it never collects
// anything a device types, only which device connected. A way to see who probes open networks on
// your own turf.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::honeypot {

struct Client {
    uint8_t mac[6];
    uint32_t connects;   // times it joined
    bool online;         // joined now
    uint32_t firstSeen;
    uint32_t lastSeen;
};

void start();
void stop();
bool running();
void poll();

const char* ssid();      // the decoy's own name, e.g. "Mantis-A3F1"
int count();
const Client& at(int index);
void clear();

}  // namespace mantis::honeypot
