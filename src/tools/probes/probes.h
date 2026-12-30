// Mantis - probe-request logger: the network names that the devices around are looking for.
//
// When a phone or laptop looks for a network it remembers, it broadcasts a "probe request" with
// the network name. Listening to them (passive) reveals the networks nearby devices have joined
// before - a recon and privacy tool. Broadcast probes (no name) are ignored; only named ones are
// kept.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::probes {

struct Probe {
    char ssid[33];
    uint32_t requests;      // probe requests seen for this name
    uint32_t deviceHash[4]; // hashes of the devices that asked, to count distinct ones
    uint8_t devices;        // distinct devices (capped at 4 for the count shown as "4+")
    int8_t bestRssi;
    uint8_t channel;
    uint32_t firstSeen;
    uint32_t lastSeen;
};

constexpr int kMaxProbes = 192;
constexpr uint32_t kFreshMs = 60000;

void start();
void stop();
bool running();
void poll();

void clear();
// Adds or updates a probed name from the C5 (sent over the link), then re-sorts.
void ingest(const char* ssid, uint32_t requests, uint8_t devices, int8_t rssi, uint8_t channel);
int count();
const Probe& at(int index);   // sorted: fresh first, most requested first
bool fresh(const Probe& p);
uint32_t requests();          // total probe requests seen

bool save(char* path, size_t size);

}  // namespace mantis::probes
