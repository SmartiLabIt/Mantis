// Mantis - debounce and auto-repeat for the navigation buttons (the 5-way rocker).
//
// Pure C++, no hardware. The UI samples the pressed buttons each loop turn (the HAL reads the pins)
// and passes the bitmask here; it returns the bits that "fired" this turn - a button just pressed
// (after debounce), and, for the buttons named in `repeatMask` (the up/down keys), again at the
// auto-repeat rate while held, so holding a direction scrolls. Which bit is which button is the HAL's
// business; this works on raw bits. Host tests: test/test_buttons.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::buttons {

constexpr uint32_t kDebounceMs = 15;      // a change must hold this long to count
constexpr uint32_t kRepeatDelayMs = 400;  // first auto-repeat after a key is held this long
constexpr uint32_t kRepeatRateMs = 120;   // then one repeat every this long

class Debouncer {
public:
    void reset();
    // `pressed`: bits of the buttons currently down. `repeatMask`: bits that auto-repeat while held.
    // `nowMs`: the current time. Returns the bits that fired this call.
    uint8_t update(uint8_t pressed, uint8_t repeatMask, uint32_t nowMs);

private:
    uint8_t stable_ = 0;      // debounced state
    uint8_t raw_ = 0;         // last raw sample
    uint32_t changedAt_ = 0;  // when raw_ last changed
    uint32_t repeatAt_ = 0;   // when the held key repeats next
};

}  // namespace mantis::buttons
