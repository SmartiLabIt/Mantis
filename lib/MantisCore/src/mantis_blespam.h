// Mantis - detection of Bluetooth LE advertisement spam (the pop-up floods some tools send).
//
// Pure C++, no hardware. A spam flood is not one odd advertisement but a churn of them: a tool
// cycles through many random addresses in seconds, each carrying the same vendor pop-up payload
// (Apple proximity pairing / "Sour Apple", Microsoft Swift Pair, Samsung, Google Fast Pair).
// A normal device keeps one address and advertises steadily. So the signal is the number of
// distinct advertisers in one vendor family within a short window.
//
// This file classifies one advertisement into a vendor family and turns a count of distinct
// advertisers into a level. The host tests check it (test/test_blespam).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::blespam {

// The vendor pop-up families spam tools abuse.
enum class Kind : uint8_t {
    None = 0,
    Apple,       // company 0x004C: proximity pairing / Continuity ("Sour Apple")
    Microsoft,   // company 0x0006: Swift Pair
    Samsung,     // company 0x0075: watch / buds pop-ups
    Google,      // service 0xFEAA / 0xFE2C: Fast Pair
};

// Classify an advertisement by its manufacturer company id and its 16-bit service UUIDs.
Kind classify(uint16_t company, const uint16_t* services, int serviceCount);
const char* kindName(Kind k);

// How worrying the churn in one family is, from the number of distinct advertisers seen recently.
enum class Level : uint8_t { None = 0, Possible = 1, Flood = 2 };

// Default thresholds: a handful of advertisers is normal; many at once is a flood.
constexpr int kPossibleAt = 8;
constexpr int kFloodAt = 16;

Level level(int distinctAdvertisers);
int severity(Level l);          // 2 Flood, 1 Possible, 0 None
const char* levelName(Level l);

}  // namespace mantis::blespam
