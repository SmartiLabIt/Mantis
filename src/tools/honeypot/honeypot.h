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

// Remote mode: when the C5 holds the radio, the decoy runs there and streams its client list over
// the link; this board keeps the table through ingest() and start()/stop() drive the C5.
void ingest(const uint8_t* mac, uint32_t connects, bool online);
void remoteSsid(const char* s);  // the decoy's name as reported by the C5

}  // namespace mantis::honeypot
