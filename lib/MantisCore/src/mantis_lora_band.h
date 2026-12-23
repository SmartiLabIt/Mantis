// Mantis - the LoRa Waterfall's arithmetic: the span of a region, the grid of bins the radio steps over, the
// zoom, and what a row of readings says (the noise floor, the peaks, the colour of a reading).
//
// - Span: EU 868 is 863-870 MHz, US 915 is 902-928 MHz, EU 433 is 433.05-434.79 MHz.
// - Grid: kBins bins across the span, the first centred half a step in. The receiver's bandwidth is the
//   step rounded up to an SX126x LoRa bandwidth, and never under 31.25 kHz: after each retune the RSSI
//   needs about 133 periods of the bandwidth to come (4.3 ms at 31.25 kHz), so a narrower one would make
//   a sweep too slow to catch short packets.
// - Zoom: a quarter of the width around a frequency, kept inside the region's span, no narrower than
//   kMinSpanHz.
// - A row is the strongest reading per bin over the sweeps of a second, in dBm (-128 = no reading).
// Host tests: test/test_lora_band.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::loraband {

constexpr int kBins = 112;
constexpr uint32_t kMinBwHz = 31250;
constexpr uint32_t kMinSpanHz = 400000;
constexpr int8_t kNone = -128;

struct Span {
    uint32_t startHz = 0;
    uint32_t endHz = 0;
    uint32_t width() const { return endHz > startHz ? endHz - startHz : 0; }
    uint32_t center() const { return startHz + width() / 2; }
};
Span planSpan(uint8_t plan);  // the plans of mantis_lora_scan: 0 EU 868, 1 US 915, 2 EU 433

struct Grid {
    uint32_t firstHz = 0;  // the centre of bin 0
    uint32_t stepHz = 0;
    uint8_t bwCode = 0x04;
    uint32_t bwHz = 125000;
    int n = 0;
};
Grid gridFor(const Span& s, int n = kBins);
uint32_t binHz(const Grid& g, int i);
int binAt(const Grid& g, uint32_t hz);  // the bin a frequency falls in, -1 outside
uint32_t bwHzOf(uint8_t code);          // an SX126x LoRa bandwidth code in Hz (7810 ... 500000)

bool canZoomIn(const Span& cur);
Span zoomIn(const Span& cur, const Span& full, uint32_t centerHz);

// The noise floor of a row: the reading a quarter of the bins are at or under (no readings left out);
// kNone when the row has none.
int floorOf(const int8_t* dbm, int n);

// The signals in a row: runs of bins at or over the threshold, each with its strongest bin, its level and
// its width in bins; strongest first. Returns how many (at most cap).
struct Peak {
    int bin = 0;
    int8_t dbm = kNone;
    int width = 0;
};
int peaks(const int8_t* dbm, int n, int threshold, Peak* out, int cap);

// The colour step of a reading over the floor: 0 within 3 dB of the floor (or no reading) ... kHeatMax at
// kHeatMax dB over it or more.
constexpr int kHeatMax = 40;
int heat(int dbm, int floor);

}  // namespace mantis::loraband
