// Mantis - battery level, read through a resistor divider on an analog pin.
//
// Made for Li-ion cells: one, several in parallel, or `cells` in series (board profile). The level
// is estimated from the voltage of each cell: approximate, more so while charging or under load.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::battery {

struct Reading {
    bool present;          // false: no cell, or the divider is not wired
    uint16_t millivolts;   // of the whole battery, smoothed
    int8_t percent;        // 0..100, -1 when not present
};

// Measures at most once a second and returns the latest reading. Board without a battery pin:
// always "not present".
Reading read();

// Level of a Li-ion cell at rest from its voltage, 0..100.
int8_t percentFromMillivolts(uint16_t mv);

}  // namespace mantis::battery
