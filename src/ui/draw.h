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

// A button with a text, outlined in the accent colour; dimmed when not enabled.
void button(Gfx& g, const Rect& r, const char* label, bool enabled = true);

// Joystick focus registry: button()/arrowButton() record each enabled control they draw so the UI can
// move a focus ring over them and activate one. beginControls() clears it before a screen draws.
void beginControls();
uint8_t controlCount();
Rect controlAt(uint8_t i);
// Register a custom focusable control (e.g. a list row) that is not a button/arrowButton.
void addControl(const Rect& r);
// The joystick legend for the footer, when what is drawn needs its own (the on-screen keyboard).
// beginControls() clears it, so it holds only for the frame that set it; nullptr: the UI's default.
void setFooterHint(const char* text);
const char* footerHint();

// The arrows of the footer's font (the GLCD font, code page 437), for the joystick legend: one per key.
// They are control codes in UTF-8, so the legend is drawn with the UTF-8 decoder off (ui.cpp does it).
// Keep a space or another string literal after one, so the hex escape ends there.
#define MANTIS_KEY_UP "\x18"
#define MANTIS_KEY_DOWN "\x19"
#define MANTIS_KEY_RIGHT "\x1A"
#define MANTIS_KEY_LEFT "\x1B"
// A button with an arrow up or down (pages), or left or right (channels).
enum class Arrow { Up, Down, Left, Right };
void arrowButton(Gfx& g, const Rect& r, Arrow arrow, bool enabled);
inline void arrowButton(Gfx& g, const Rect& r, bool up, bool enabled) {
    arrowButton(g, r, up ? Arrow::Up : Arrow::Down, enabled);
}
// Four signal bars for a level in dBm, bottom left at x, y.
void signalBars(Gfx& g, int16_t x, int16_t y, int rssi, bool dim);

// A spinning ring of dots centred on (cx, cy), radius r, in `color`. Animates from millis(): call it
// every frame (the screen's update() returning true) to show a slow or blocking job is working.
void spinner(Gfx& g, int16_t cx, int16_t cy, int16_t r, uint16_t color);

// A small spinner tucked into the right end of a list/scan header, to show a scan is in progress
// (the C5 is working, not stuck). Call it while the scan runs; pair it with greyed-out buttons.
void busySpinner(Gfx& g, const Rect& header);

// A small vector icon of radius r centred on (cx, cy), in `color`. Known names: "wifi", "attack",
// "bluetooth", "system", "clock", "sd", "info", "touch", "monitor", "battery", "ethernet"; others:
// a dot.
void icon(Gfx& g, const char* name, int16_t cx, int16_t cy, int16_t r, uint16_t color);
// Draws `text` from x, cut with "..." if wider than maxWidth (with the current font).
void fitted(Gfx& g, const char* text, int16_t x, int16_t y, int16_t maxWidth);

// Draws `text` word-wrapped within maxWidth, one line every lineHeight, from (x, y) with the current
// font and top-left datum. Returns the y just below the last line. Use it where there is room below
// (an empty-list hint, an info panel), so nothing is truncated.
int16_t wrapped(Gfx& g, const char* text, int16_t x, int16_t y, int16_t maxWidth, int16_t lineHeight);

}  // namespace mantis::ui::draw

namespace mantis::ui {

// "now", "12 s ago", "4 min ago", "2 h ago" for a millis() time.
void agoText(uint32_t ms, char* buf, unsigned size);

}  // namespace mantis::ui
