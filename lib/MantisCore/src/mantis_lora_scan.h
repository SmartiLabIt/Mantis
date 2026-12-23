// Mantis - the LoRa Scanner's plans: the frequencies and bandwidths worth a look in a region, and the known
// networks that use them, to tell from what a sweep finds there (an SF, and whether a packet decoded with
// a sync word) which network is on the air.
//
// - A plan is a region: EU 868, US 915 or EU 433. Its known networks: the LoRaWAN uplink channels (sync
//   0x34, any SF), the Meshtastic presets (sync 0x2B; the frequency is the one the preset's default channel
//   name picks in the region's band), the MeshCore presets (sync 0x12), the Reticulum example interface and
//   the Mantis Messaging channel (both 0x12).
// - The targets are the distinct frequency + bandwidth pairs of those networks, each with the sync words to
//   try there (up to two, tried in turn), plus a few channels used by other gear.
// - identify() lists the known networks a finding matches: frequency and bandwidth, the SF, and the sync
//   word when a packet decoded with it (0 = any: a signal seen whose code is unknown).
// Host tests: test/test_lora_scan.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::lorascan {

enum Plan : uint8_t { PlanEu868 = 0, PlanUs915 = 1, PlanEu433 = 2, PlanCount = 3 };
const char* planName(uint8_t plan);  // "EU 868", "US 915", "EU 433"

enum Net : uint8_t { NetOther = 0, NetLoRaWan, NetMeshtastic, NetMeshCore, NetReticulum, NetMantis };
const char* netName(uint8_t net);  // "LoRaWAN", "Meshtastic", ...

struct Known {
    uint8_t net = NetOther;
    const char* name = "";  // the preset within the network: "LongFast", "EU/UK Narrow", "" (LoRaWAN)...
    uint32_t freqHz = 0;
    uint32_t bwHz = 0;
    uint8_t sf = 0;          // 0 = any (LoRaWAN uses them all)
    uint8_t sync = 0;
    int8_t preset = -1;      // the preset (Meshtastic, MeshCore) or frequency (Messaging) index of its tool
};
constexpr int kMaxKnown = 40;
// The known networks of a plan; returns how many (at most cap).
int knownOf(uint8_t plan, Known* out, int cap);

struct Target {
    uint32_t freqHz = 0;
    uint32_t bwHz = 0;
    uint8_t sync[2] = {0, 0};
    uint8_t nSync = 0;
    char label[28] = "";  // the networks there: "LoRaWAN / Mantis", "Meshtastic / MeshCore"...
};
constexpr int kMaxTargets = 24;
// The frequency + bandwidth pairs to visit, in plan order; returns how many (at most cap).
int targetsOf(uint8_t plan, Target* out, int cap);

// The known networks of `plan` at this frequency and bandwidth, at this SF (`sf` 0 = any) and decoded with
// this sync word (`sync` 0 = any). Returns how many (at most cap).
int identify(uint8_t plan, uint32_t freqHz, uint32_t bwHz, uint8_t sf, uint8_t sync, Known* out, int cap);

// The Monitor's sweep listens at each SF in turn for this long (120 ms at SF7-9 ... 520 ms at SF12 at
// 125 kHz; the same number of symbols at every bandwidth).
uint32_t sfListenMs(uint8_t sf, uint32_t bwHz);

// The Scanner's sweep hops a channel-activity detection (CAD, 8 symbols) over the SFs: SF7 and SF8 - the
// short packets - between each of the slower ones, so a packet on the air is caught at its SF whether its
// preamble or its payload is passing. One pass of kHopSf, and how long it takes at a bandwidth, in ms
// (the CADs, setting the radio up for each, and one RSSI reading).
constexpr uint8_t kHopSf[] = {7, 8, 9, 7, 8, 10, 7, 8, 11, 7, 8, 12};
constexpr int kHopN = static_cast<int>(sizeof(kHopSf) / sizeof(kHopSf[0]));
uint32_t cadMs(uint8_t sf, uint32_t bwHz);  // one 8-symbol CAD
uint32_t hopCycleMs(uint32_t bwHz);

// The SX126x bandwidth code of a bandwidth in Hz (the nearest at or above; 125 kHz if unknown).
uint8_t bwCode(uint32_t bwHz);

}  // namespace mantis::lorascan
