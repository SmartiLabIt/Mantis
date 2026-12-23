// Mantis - the LoRa Waterfall's arithmetic. See mantis_lora_band.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_lora_band.h"

#include "mantis_lora_scan.h"

namespace mantis::loraband {

Span planSpan(uint8_t plan) {
    Span s;
    switch (plan) {
    case lorascan::PlanUs915:
        s.startHz = 902000000u;
        s.endHz = 928000000u;
        break;
    case lorascan::PlanEu433:
        s.startHz = 433050000u;
        s.endHz = 434790000u;
        break;
    default:
        s.startHz = 863000000u;
        s.endHz = 870000000u;
        break;
    }
    return s;
}

uint32_t bwHzOf(uint8_t code) {
    switch (code) {
    case 0x00: return 7810u;
    case 0x08: return 10420u;
    case 0x01: return 15630u;
    case 0x09: return 20830u;
    case 0x02: return 31250u;
    case 0x0A: return 41670u;
    case 0x03: return 62500u;
    case 0x05: return 250000u;
    case 0x06: return 500000u;
    default: return 125000u;
    }
}

Grid gridFor(const Span& s, int n) {
    Grid g;
    if (n < 1) n = 1;
    g.n = n;
    g.stepHz = s.width() / static_cast<uint32_t>(n);
    if (g.stepHz == 0) g.stepHz = 1;
    g.firstHz = s.startHz + g.stepHz / 2;
    g.bwCode = lorascan::bwCode(g.stepHz < kMinBwHz ? kMinBwHz : g.stepHz);
    g.bwHz = bwHzOf(g.bwCode);
    return g;
}

uint32_t binHz(const Grid& g, int i) { return g.firstHz + static_cast<uint32_t>(i) * g.stepHz; }

int binAt(const Grid& g, uint32_t hz) {
    const uint32_t start = g.firstHz - g.stepHz / 2;
    if (hz < start || g.stepHz == 0) return -1;
    const uint32_t i = (hz - start) / g.stepHz;
    return i < static_cast<uint32_t>(g.n) ? static_cast<int>(i) : -1;
}

bool canZoomIn(const Span& cur) { return cur.width() / 4 >= kMinSpanHz; }

Span zoomIn(const Span& cur, const Span& full, uint32_t centerHz) {
    if (!canZoomIn(cur)) return cur;
    const uint32_t w = cur.width() / 4;
    Span z;
    z.startHz = centerHz > w / 2 ? centerHz - w / 2 : 0;
    if (z.startHz < full.startHz) z.startHz = full.startHz;
    if (z.startHz + w > full.endHz) z.startHz = full.endHz - w;
    z.endHz = z.startHz + w;
    return z;
}

int floorOf(const int8_t* dbm, int n) {
    int8_t v[256];
    int m = 0;
    for (int i = 0; i < n && m < 256; ++i)
        if (dbm[i] != kNone) v[m++] = dbm[i];
    if (m == 0) return kNone;
    for (int i = 1; i < m; ++i)  // insertion sort: a row is a hundred values
        for (int j = i; j > 0 && v[j - 1] > v[j]; --j) {
            const int8_t t = v[j];
            v[j] = v[j - 1];
            v[j - 1] = t;
        }
    return v[m / 4];
}

int peaks(const int8_t* dbm, int n, int threshold, Peak* out, int cap) {
    int k = 0;
    for (int i = 0; i < n;) {
        if (dbm[i] == kNone || dbm[i] < threshold) {
            ++i;
            continue;
        }
        Peak p;
        p.bin = i;
        p.dbm = dbm[i];
        int j = i;
        while (j < n && dbm[j] != kNone && dbm[j] >= threshold) {
            if (dbm[j] > p.dbm) {
                p.dbm = dbm[j];
                p.bin = j;
            }
            ++j;
        }
        p.width = j - i;
        // Keep the strongest cap runs, strongest first.
        int at = k < cap ? k : cap;
        while (at > 0 && out[at - 1].dbm < p.dbm) {
            if (at < cap) out[at] = out[at - 1];
            --at;
        }
        if (at < cap) {
            out[at] = p;
            if (k < cap) ++k;
        }
        i = j;
    }
    return k;
}

int heat(int dbm, int floor) {
    if (dbm == kNone || floor == kNone) return 0;
    const int over = dbm - floor;
    if (over <= 3) return 0;
    return over >= kHeatMax ? kHeatMax : over;
}

}  // namespace mantis::loraband
