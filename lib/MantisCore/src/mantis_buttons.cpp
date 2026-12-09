// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_buttons.h"

namespace mantis::buttons {

void Debouncer::reset() {
    stable_ = 0;
    raw_ = 0;
    changedAt_ = 0;
    repeatAt_ = 0;
}

uint8_t Debouncer::update(uint8_t pressed, uint8_t repeatMask, uint32_t now) {
    if (pressed != raw_) {  // a change restarts the debounce window
        raw_ = pressed;
        changedAt_ = now;
    }
    const uint8_t newStable = (now - changedAt_ >= kDebounceMs) ? raw_ : stable_;
    const uint8_t newlyPressed = static_cast<uint8_t>(newStable & ~stable_);  // 0 -> 1 edges
    uint8_t fired = newlyPressed;

    const uint8_t heldRepeat = static_cast<uint8_t>(newStable & repeatMask);
    if (newlyPressed & repeatMask) {
        repeatAt_ = now + kRepeatDelayMs;  // just pressed a repeat key: wait the long delay first
    } else if (heldRepeat != 0 && static_cast<int32_t>(now - repeatAt_) >= 0) {
        fired = static_cast<uint8_t>(fired | heldRepeat);  // key held past the deadline: repeat
        repeatAt_ = now + kRepeatRateMs;
    }

    stable_ = newStable;
    return fired;
}

}  // namespace mantis::buttons
