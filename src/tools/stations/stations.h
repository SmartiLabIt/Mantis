// Mantis - Wi-Fi station (client device) tracker: the phones, laptops and other devices around,
// from the frames they send. Passive: it only listens.
//
// Every Wi-Fi device sends frames with its MAC address. From them Mantis builds a list of the
// devices around, their signal, the network each is joined to (if any), and the networks each is
// looking for (its probe requests). Many phones use a random MAC for privacy: Mantis marks those.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::stations {

struct Station {
    uint8_t mac[6];
    bool randomMac;       // locally-administered address: a privacy MAC, not the real one
    int8_t rssi;          // last heard, dBm
    int8_t bestRssi;
    uint8_t channel;
    uint8_t bssid[6];     // the access point it is joined to
    bool hasAp;
    char probe[33];       // the last network name it looked for (probe request); empty if none
    uint32_t packets;
    uint32_t firstSeen;   // millis()
    uint32_t lastSeen;
};

constexpr int kMaxStations = 128;
constexpr uint32_t kFreshMs = 30000;

void start();
void stop();
bool running();
void poll();              // called by the tool each turn of the main loop

void clear();
// Adds or updates a station from outside the local radio (one tracked by the C5 and sent over the
// link), then re-sorts. Lets the S3 show the C5's devices.
void ingest(const uint8_t mac[6], int8_t rssi, uint8_t channel, const uint8_t bssid[6], bool hasAp,
            const char* probe);
int count();
const Station& at(int index);     // sorted: fresh first, strongest first
bool fresh(const Station& s);
uint32_t frames();                // frames seen since start

// "Apple", "Samsung", "Google"... from the address, or "" (empty for a random MAC).
const char* vendor(const Station& s);

bool save(char* path, size_t size);   // CSV on the SD card

}  // namespace mantis::stations
