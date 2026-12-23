// Mantis - tool "lorascan": the LoRa Scanner. It visits, one after the other, the frequencies and bandwidths
// of the known LoRa networks of a region (LoRaWAN, Meshtastic, MeshCore, Reticulum, Mantis - see
// lib/MantisCore/src/mantis_lora_scan.h) and runs the spreading-factor sweep of the Monitor at each: a
// preamble confirmed by a channel-activity detection says LoRa is in use at that SF (whatever its sync
// word), a packet that decodes with the sync word of a network there says which network it is. The
// results add up round after round, so the networks around show up the longer it runs.
//
// It runs on the board with the display (the S3) and drives the SX1262 on the C5 over the link. Receive
// only.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "mantis_lora_scan.h"

namespace mantis::lorascantool {

constexpr int kSfN = 6;  // SF7..SF12

struct SfStat {
    uint16_t seen = 0;     // visits with a signal at this SF (LoRa confirmed: a header, or a CAD)
    uint16_t decoded = 0;  // visits where a packet decoded with the sync word tried
    uint8_t decSync = 0;   // the sync word of the last decode
    int8_t rssi = 0;       // the signal last measured there (0 = not measured: a CAD alone)
    uint32_t lastMs = 0;   // when it was last seen
};

struct Result {
    uint32_t visits = 0;
    SfStat sf[kSfN];
    int8_t peak = 0;       // the highest RSSI of the visits (any signal, LoRa or not), 0 = none yet
    uint32_t lastMs = 0;   // the last activity at any SF
};

// What was found at a target, the SF with the most to say first (decoded, else the most seen), and the
// known networks it matches.
struct Finding {
    bool any = false;
    bool decoded = false;
    uint8_t sf = 0;
    uint8_t sync = 0;  // decoded: the sync word that worked
    int nKnown = 0;
    lorascan::Known known[3];
    // Seen but not decoded, on a channel whose band overlaps one where a packet did decode: most likely that
    // signal (a wider chirp seen through a narrower band has the slope of a lower SF - SF11 at 250 kHz looks
    // like SF9 at 125 kHz and SF7 at 62.5 kHz - and a strong one spills into the channel next door). The
    // target it points to, -1 = none.
    int likely = -1;
};

void start();  // from the first target (the screen opens)
void stop();
void poll();
bool running();
bool radioUp();  // the C5's receive is answering

uint8_t plan();
void setPlan(uint8_t p);  // kept on the device; clears the results
void clear();

int targetCount();
const lorascan::Target& target(int i);
const Result& result(int i);
int current();            // the target being visited, -1 = none
uint8_t currentSync();
int progressPct();        // of the current visit
uint32_t rounds();        // full passes over the targets
int activeCount();        // targets where something was seen
// The display order into out: a decode first, then LoRa seen, then seen but likely a neighbour's signal, then
// nothing; up the band within each. Returns how many.
int ordered(int* out, int cap);

Finding finding(int i);
// One line for a finding: "Meshtastic LongFast", "LoRaWAN", "SF9: Meshtastic MediumFast?", "SF9, sync
// unknown", "SF10, sync 0x12", "likely 869.525/250"; with nothing found, the networks the target is for.
void describe(int i, const Finding& f, char* out, size_t n);
void knownName(const lorascan::Known& k, char* out, size_t n);  // "Meshtastic LongFast", "LoRaWAN"...

uint32_t changes();

// The Scanner hands a finding to the Sniffer: the settings it opens with, once.
struct Tune {
    uint32_t freqHz = 0;
    uint8_t bw = 0x04;  // SX126x bandwidth code
    uint8_t sf = 7;
    uint8_t sync = 0x12;
};
void handOff(const Tune& t);
bool takeHandOff(Tune& t);

}  // namespace mantis::lorascantool
