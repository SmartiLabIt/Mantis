// Mantis - signal (RSSI) timeline ring buffer. See mantis_signal.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_signal.h"

namespace mantis::signal {

void Track::reset() {
    for (int i = 0; i < kMax; ++i) buf_[i] = 0;
    count_ = 0;
    head_ = 0;
}

void Track::push(int8_t rssi) {
    buf_[head_] = rssi;
    head_ = (head_ + 1) % kMax;
    if (count_ < kMax) ++count_;
}

int8_t Track::at(int i) const {
    if (i < 0 || i >= count_) return 0;
    // The oldest sample is at (head_ - count_) modulo kMax.
    const int first = (head_ - count_ + kMax * 2) % kMax;
    return buf_[(first + i) % kMax];
}

int8_t Track::newest() const { return count_ > 0 ? at(count_ - 1) : 0; }

int Track::heardCount() const {
    int n = 0;
    for (int i = 0; i < count_; ++i) {
        if (at(i) != 0) ++n;
    }
    return n;
}

int8_t Track::min() const {
    int8_t m = 0;  // 0 = none heard yet
    for (int i = 0; i < count_; ++i) {
        const int8_t v = at(i);
        if (v != 0 && (m == 0 || v < m)) m = v;
    }
    return m;
}

int8_t Track::max() const {
    int8_t m = 0;
    for (int i = 0; i < count_; ++i) {
        const int8_t v = at(i);
        if (v != 0 && (m == 0 || v > m)) m = v;
    }
    return m;
}

int Track::avg() const {
    int sum = 0;
    int n = 0;
    for (int i = 0; i < count_; ++i) {
        const int8_t v = at(i);
        if (v != 0) {
            sum += v;
            ++n;
        }
    }
    return n > 0 ? sum / n : 0;
}

}  // namespace mantis::signal
