// Mantis - user interface on the display: splash screen, status bar, menu, screens.
// Built only for the boards with a display (MANTIS_HAS_DISPLAY). See docs/ui.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include "mantis_cli.h"

namespace mantis::ui {

// Starts the display and shows the splash screen. False if the board has no display.
bool begin();

// Adds the console commands of the display: screenshot, tap, bright, touchcal.
void addCommands(CommandTable& commands);

// Touch, refresh, screens. Never blocks.
void loop();

// True when the interface should show a key/row selection cursor to be driven by the navigation
// joystick: the board has the buttons wired (CapButtons), or they are being simulated for a test.
// Screens gate their selection highlight on this so a touch-only board stays visually touch-only.
bool navByButtons();

// True while the menu is shown, no tool screen open (a background job may then take a radio safely).
bool onMenu();

// A question in a box over the screen: a title, up to three lines, and two buttons. `onYes` runs when the
// first is chosen (from the main loop); the second just closes it. Touch, or the joystick: Up/Down pick,
// OK chooses, Back is the second button. Nothing else takes input while it is shown.
void ask(const char* title, const char* line1, const char* line2, const char* line3, const char* yes,
         const char* no, void (*onYes)());

// Opens the registered tool screen with this exact title (for a cross-link from another screen's
// button, e.g. the SD card screen's "Web share"); with a section, only a screen of that section (two
// screens are called "Monitor": Wi-Fi's and LoRa's). False if no screen matches.
bool openScreenTitled(const char* title, const char* section = nullptr);

// Stand-by: the single place that puts the whole device to sleep - GPS to backup, the C5 to deep
// sleep over the link, the display and backlight off - then light-sleeps the S3, which resumes in
// place on a touch (polled over SPI) and wakes the C5 again. Not a real power-off (that will be a
// physical switch on the battery). Called by the Power screen's Stand By button and by the auto-off
// timeout. The auto-off setting is a list of presets ("Never" first). Future modules power down here.
void standby();
int sleepPresetCount();
int sleepPreset();
const char* sleepPresetLabel(int i);
void cycleSleepPreset();

}  // namespace mantis::ui
