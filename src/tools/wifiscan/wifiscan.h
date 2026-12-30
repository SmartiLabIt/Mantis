// Mantis - Wi-Fi scanner: the access points around, from their beacons.
//
// The scan is passive: the radio only listens on each channel for the beacons that access points
// send about ten times a second, and never transmits. One pass over all the channels takes about
// two seconds at 2.4 GHz; the scanner repeats it and keeps a table of what it heard.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::wifiscan {

// Radio standards an access point announces.
enum Phy : uint8_t {
    PhyB = 1 << 0, PhyG = 1 << 1, PhyN = 1 << 2, PhyA = 1 << 3, PhyAc = 1 << 4, PhyAx = 1 << 5,
};

struct Network {
    uint8_t bssid[6];
    char ssid[33];        // empty: hidden network
    uint8_t channel;
    int8_t rssi;          // last heard, dBm
    int8_t bestRssi;      // strongest heard
    uint8_t auth;         // wifi_auth_mode_t
    uint8_t phy;          // Phy bits
    bool wps;
    uint32_t firstSeen;   // millis()
    uint32_t lastSeen;
    uint16_t heard;       // passes in which it was heard
};

constexpr int kMaxNetworks = 200;  // both bands in a busy place (80 filled up before 0.1.7)
constexpr uint32_t kFreshMs = 30000;        // not heard for longer: shown as gone
constexpr uint32_t kDefaultDwellMs = 150;   // listening time per channel; a beacon comes every ~102 ms

// Listening time per channel, 50 to 1500 ms: longer finds weak networks, a pass takes longer.
void setDwell(uint32_t ms);
uint32_t dwell();

void start();
void stop();
bool running();
// Called by the tool at every turn of the main loop.
void poll();

void clear();
// Adds or updates a network in the table from outside the local radio (e.g. one scanned by the C5
// and sent over the inter-board link), then re-sorts. Lets the S3 show the C5's networks.
void ingest(const uint8_t bssid[6], const char* ssid, uint8_t channel, int8_t rssi, uint8_t auth,
            uint8_t phy, bool wps);
int count();
// Sorted: networks still heard first, strongest first.
const Network& at(int index);
// Finds a network by its BSSID in the table; false if it has not been seen. Gives its channel.
bool find(const uint8_t* bssid, Network& out);
bool fresh(const Network& n);
uint32_t passes();       // complete passes since start()

const char* authName(uint8_t auth);
void phyText(uint8_t phy, char* buf, size_t size);
// "2.4 GHz" or "5 GHz"
const char* band(uint8_t channel);

// Saves the table as CSV on the SD card; writes the file name into `path`.
bool save(char* path, size_t size);

}  // namespace mantis::wifiscan
