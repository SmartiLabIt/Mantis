// Mantis - 2.4 GHz activity spectrum from an nRF24L01+. See mantis_nrf24.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_nrf24.h"

namespace mantis::nrf24 {

namespace {
constexpr int kHitStep = 40;    // a hit adds this much level (saturating at kLevelMax)
constexpr int kDecayShift = 2;  // decay removes level >> this (a quarter) each sweep, min 1
}  // namespace

void Spectrum::reset() {
    for (int i = 0; i < kChannels; ++i) level_[i] = 0;
}

void Spectrum::loadLevels(const uint8_t levels[kChannels]) {
    for (int i = 0; i < kChannels; ++i) level_[i] = levels[i];
}

void Spectrum::sample(int channel, bool hit) {
    if (channel < 0 || channel >= kChannels || !hit) return;
    const int v = level_[channel] + kHitStep;
    level_[channel] = v > kLevelMax ? kLevelMax : static_cast<uint8_t>(v);
}

void Spectrum::decay() {
    for (int i = 0; i < kChannels; ++i) {
        uint8_t d = static_cast<uint8_t>(level_[i] >> kDecayShift);
        if (d == 0 && level_[i] > 0) d = 1;   // always reach zero when activity stops
        level_[i] = static_cast<uint8_t>(level_[i] - d);
    }
}

uint8_t Spectrum::level(int channel) const {
    if (channel < 0 || channel >= kChannels) return 0;
    return level_[channel];
}

int Spectrum::peakChannel() const {
    int best = -1;
    int bestV = 0;
    for (int i = 0; i < kChannels; ++i) {
        if (level_[i] > bestV) {
            bestV = level_[i];
            best = i;
        }
    }
    return best;
}

int Spectrum::activeCount(uint8_t threshold) const {
    int n = 0;
    for (int i = 0; i < kChannels; ++i)
        if (level_[i] >= threshold) ++n;
    return n;
}

bool Spectrum::jammerSuspected(uint8_t level, int percent) const {
    return activeCount(level) * 100 >= kChannels * percent;
}

int Spectrum::wifiChannel(int c) {
    if (c < 1 || c > 95) return 0;        // 2401..2495 MHz: the 2.4 GHz Wi-Fi band
    const int f = 2400 + c;               // MHz
    if (f >= 2474) return 14;             // channel 14 is centred at 2484 MHz
    int n = (f - 2412 + 2) / 5 + 1;       // channel 1 is centred at 2412 MHz, 5 MHz apart
    if (n < 1) n = 1;
    if (n > 13) n = 13;
    return n;
}

}  // namespace mantis::nrf24
