// Mantis - Bluetooth LE advertisement spam detection. See mantis_blespam.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_blespam.h"

namespace mantis::blespam {

namespace {
constexpr uint16_t kApple = 0x004C;
constexpr uint16_t kMicrosoft = 0x0006;
constexpr uint16_t kSamsung = 0x0075;
constexpr uint16_t kFastPairA = 0xFEAA;  // Eddystone / Fast Pair
constexpr uint16_t kFastPairB = 0xFE2C;  // Google Fast Pair
}  // namespace

Kind classify(uint16_t company, const uint16_t* services, int serviceCount) {
    if (company == kApple) return Kind::Apple;
    if (company == kMicrosoft) return Kind::Microsoft;
    if (company == kSamsung) return Kind::Samsung;
    for (int i = 0; services != nullptr && i < serviceCount; ++i) {
        if (services[i] == kFastPairA || services[i] == kFastPairB) return Kind::Google;
    }
    return Kind::None;
}

const char* kindName(Kind k) {
    switch (k) {
        case Kind::Apple: return "Apple pop-up";
        case Kind::Microsoft: return "Microsoft Swift Pair";
        case Kind::Samsung: return "Samsung pop-up";
        case Kind::Google: return "Google Fast Pair";
        case Kind::None: return "";
    }
    return "";
}

Level level(int distinctAdvertisers) {
    if (distinctAdvertisers >= kFloodAt) return Level::Flood;
    if (distinctAdvertisers >= kPossibleAt) return Level::Possible;
    return Level::None;
}

int severity(Level l) { return static_cast<int>(l); }

const char* levelName(Level l) {
    switch (l) {
        case Level::Flood: return "Flood";
        case Level::Possible: return "Possible";
        case Level::None: return "None";
    }
    return "";
}

}  // namespace mantis::blespam
