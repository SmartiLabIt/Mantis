// Mantis - colours, fonts and sizes of the user interface.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "ui/gfx.h"

namespace mantis::ui::theme {

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// Colours (RGB565). The accent is the green of the Mantis logo, #BBFA15.
inline constexpr uint16_t kBackground  = rgb(0, 0, 0);
inline constexpr uint16_t kAccent      = rgb(0xBB, 0xFA, 0x15);
inline constexpr uint16_t kOnAccent    = rgb(0, 0, 0);
inline constexpr uint16_t kOnAccentDim = rgb(40, 60, 0);
inline constexpr uint16_t kText        = rgb(235, 235, 235);
inline constexpr uint16_t kTextDim     = rgb(130, 130, 130);
inline constexpr uint16_t kTextFaint   = rgb(96, 96, 96);
inline constexpr uint16_t kBar         = rgb(20, 20, 20);
inline constexpr uint16_t kPanel       = rgb(24, 28, 34);   // icon badge, card background
inline constexpr uint16_t kPanelSel    = rgb(34, 40, 48);   // the selected menu row
inline constexpr uint16_t kSeparator   = rgb(42, 42, 42);
inline constexpr uint16_t kWarning     = rgb(255, 170, 0);
inline constexpr uint16_t kError       = rgb(255, 72, 72);
inline constexpr uint16_t kCyan        = rgb(34, 211, 238);   // Bluetooth, info
inline constexpr uint16_t kBlue        = rgb(80, 150, 255);

// 24-bit versions, for blending the logo.
inline constexpr uint32_t kBackground24 = 0x000000;
inline constexpr uint32_t kAccent24     = 0xBBFA15;

// Fonts
inline const lgfx::IFont* const kFontTitle = &lgfx::fonts::FreeSansBold18pt7b;  // splash
inline const lgfx::IFont* const kFontBold  = &lgfx::fonts::FreeSansBold9pt7b;   // bar, menu
inline const lgfx::IFont* const kFontText  = &lgfx::fonts::FreeSans9pt7b;       // body text
inline const lgfx::IFont* const kFontSmall = &lgfx::fonts::Font2;               // details
inline const lgfx::IFont* const kFontTiny  = &lgfx::fonts::Font0;               // footer joystick legend

// Layout (portrait, 240 x 320)
inline constexpr int16_t kStatusBarHeight = 23;  // 22 + the accent line
inline constexpr int16_t kFooterHeight = 21;
inline constexpr int16_t kMenuItemHeight = 35;  // 7 rows fit a page (interfaces incl. Modules + Power)

}  // namespace mantis::ui::theme
