// Mantis - the display, its touch screen and backlight, set up from the board profile.
//
// Screens draw into a frame buffer in PSRAM (canvas()), then present() sends it to the panel in
// one go: no flicker, and the console can take a screenshot of exactly what is shown.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_cli.h"
#include "ui/gfx.h"

namespace mantis::ui::display {

// Starts the panel described by the board profile. False if there is none or it fails.
bool begin();
bool ready();

int16_t width();
int16_t height();

// Where to draw, then present() to show it.
Gfx& canvas();
void present();
bool hasFrameBuffer();

// Draws directly on the panel (splash before the frame buffer, calibration).
Gfx& panel();

// Touch, in screen coordinates. False when not touched.
bool touched(int16_t& x, int16_t& y);
bool touchCalibrated();
// Whether the touch controller answers on SPI, for the Diagnostics screen: the XPT2046's own
// temperature input reads mid-scale; a missing chip or a broken T_DO/T_CS line reads all zeros or all
// ones. `raw` gets the 12-bit reading.
bool touchResponds(uint16_t* raw = nullptr);
// Asks to touch the four corners, then saves the result. Blocks until done.
void calibrateTouch();

// Backlight 0..100 %, kept across restarts.
void setBrightness(uint8_t percent);
uint8_t brightness();
// Turn the backlight on or off without saving the level (for deep sleep): the screen comes back as it
// was on wake, and a sleep never leaves the saved brightness at 0.
void setBacklight(bool on);

// SPI clock of the panel in use, in Hz: the one of the board profile, unless another one was saved.
uint32_t clock();
// Saves the SPI clock of the panel (0: back to the profile), used from the next start, and
// returns it. Long wires on a breadboard may need a slower clock than the profile's.
uint32_t setClock(uint32_t hz);
// Touches seen since the start, and where the last one was (screen coordinates).
uint32_t touchCount();
void lastTouch(int16_t& x, int16_t& y);
// Reads the status register of the panel controller (ILI9341 09h, "read display status"). Needs
// the SDO (MISO) pin of the panel wired to the MISO of the bus: otherwise it reads as all zeros
// or all ones. False if there is no display.
bool readPanelStatus(uint32_t& status);
// Looks for swapped wires: tries every order of the CS, DC and RESET pins of the profile, and
// SCK/MOSI swapped, driving the pins by hand, and prints which ones make the panel answer.
// Needs SDO (MISO) wired. Stops the display: restart afterwards.
void probeWiring(Output& out);
// Shows plain colours on the panel, then a labelled pattern, to check the wiring and the colour
// order. Blocks until the screen is touched, at most about 18 seconds; the caller redraws.
void testPattern();

// Writes the frame buffer to the console as base64 RGB565 rows (tools/screenshot.py reads it).
void screenshot(Output& out);

}  // namespace mantis::ui::display
