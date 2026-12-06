// Mantis - how closely a Bluetooth tracker is shadowing you, from what the BLE scanner has seen.
//
// Pure C++, no hardware: the tracker monitor feeds it one observation per tracker (when it was
// first and last heard, how many advertisements, whether it says it is away from its owner) and it
// returns a level. The host tests check it (test/test_tracker).
//
// A tracker (AirTag, SmartTag, Tile, ...) that is away from its owner and keeps appearing over a
// long span is the shape of one travelling with you. A passive scanner on one spot cannot prove
// movement, so this is a proxy: a separated tracker heard steadily for a long time is flagged for a
// closer look, not declared a certainty.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::tracker {

enum class Level {
    Nearby = 0,      // a tracker is in range
    Lingering = 1,   // it has stayed around a while
    Following = 2,   // away from its owner and around for a long time: worth a look
};

struct Observation {
    uint32_t firstSeenMs = 0;  // when the tracker was first heard
    uint32_t lastSeenMs = 0;   // when it was last heard
    uint32_t heard = 0;        // advertisements received from it
    bool separated = false;    // it advertises that it is away from its owner
};

struct Thresholds {
    uint32_t lingerMs = 120000;  // present at least this long: lingering
    uint32_t followMs = 300000;  // present this long and separated: following
    uint32_t staleMs = 60000;    // not heard for this long: treat as gone
    uint32_t minHeard = 10;      // at least this many advertisements (steady presence)
};

// Classify one tracker observation at time `nowMs`.
Level classify(const Observation& o, uint32_t nowMs, const Thresholds& t = Thresholds{});

int severity(Level l);           // 2 Following, 1 Lingering, 0 Nearby
const char* levelText(Level l);
bool isConcern(Level l);         // Lingering or Following

}  // namespace mantis::tracker
