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

// Power: deep sleep now (wakes on a touch or RESET), and the auto-sleep-after-inactivity setting (a
// list of presets, "Never" first), used by the Power screen. The loop() sleeps on its own when idle.
void sleepNow();
int sleepPresetCount();
int sleepPreset();
const char* sleepPresetLabel(int i);
void cycleSleepPreset();

}  // namespace mantis::ui
