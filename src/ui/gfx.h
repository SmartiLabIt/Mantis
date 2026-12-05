// Mantis - graphics library. Included only by the code built with MANTIS_HAS_DISPLAY.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

namespace mantis::ui {

// What screens draw on: the frame buffer, or the panel itself when there is no room for one.
using Gfx = lgfx::LovyanGFX;

struct Rect {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
    bool contains(int16_t px, int16_t py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

}  // namespace mantis::ui
