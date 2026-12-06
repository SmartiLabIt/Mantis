// Mantis - a ring buffer of Wi-Fi signal (RSSI) samples over time, for the per-AP signal timeline.
//
// Pure C++, no hardware: the signal tool pushes one sample at a steady cadence (the last RSSI heard
// from the locked access point, or 0 for a gap when it was not heard), and the screen draws the
// buffer as a line. The buffer also gives the lowest, highest and average over the samples that were
// actually heard. The host tests check it (test/test_signal).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::signal {

class Track {
public:
    static constexpr int kMax = 120;  // samples kept

    void reset();
    // Add a sample: an RSSI in dBm, or 0 for "not heard" (a gap in the line).
    void push(int8_t rssi);

    int count() const { return count_; }                 // samples in the buffer (up to kMax)
    int8_t at(int i) const;                               // i: 0 = oldest .. count()-1 = newest
    int8_t newest() const;                                // the last sample, or 0 if empty
    int heardCount() const;                               // samples that were actually heard (non-zero)

    int8_t min() const;   // strongest-to-weakest over the heard samples; 0 if none heard
    int8_t max() const;
    int avg() const;      // average over the heard samples; 0 if none heard

private:
    int8_t buf_[kMax] = {};
    int count_ = 0;
    int head_ = 0;  // index of the next write; the oldest is here when full
};

}  // namespace mantis::signal
