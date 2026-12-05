// Mantis - drawing helpers shared by the screens.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "ui/gfx.h"

namespace mantis::ui::draw {

// Draws a 4-bit alpha map (logo, wordmarks) in `fg24` over a background of `bg24` (0xRRGGBB).
void alphaMap(Gfx& g, int16_t x, int16_t y, uint16_t w, uint16_t h, const uint8_t* data,
              uint32_t fg24, uint32_t bg24);

// The same, centred horizontally on `cx`.
void alphaMapCentered(Gfx& g, int16_t cx, int16_t y, uint16_t w, uint16_t h, const uint8_t* data,
                      uint32_t fg24, uint32_t bg24);

// "label  value" row, label dimmed, used by the information screens.
void keyValue(Gfx& g, int16_t x, int16_t y, const char* key, const char* value);

}  // namespace mantis::ui::draw
