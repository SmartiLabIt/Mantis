// Mantis - the settings one LoRa screen hands to another it opens: the Scanner opens the Sniffer on what it
// found, the Waterfall opens the Monitor on a frequency. The screen opened takes them once, in enter().
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::ui::loratune {

struct Tune {
    uint32_t freqHz = 0;
    uint8_t bw = 0x04;  // SX126x bandwidth code
    uint8_t sf = 7;
    uint8_t sync = 0x12;
};

void handOff(const Tune& t);
bool take(Tune& t);  // false when nothing was handed over (or it was taken already)

}  // namespace mantis::ui::loratune
