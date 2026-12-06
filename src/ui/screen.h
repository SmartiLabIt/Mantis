// Mantis - screens of the user interface.
//
// The main menu lists every screen whose required capabilities the board has. A screen draws the
// content area below the status bar; the status bar, the back arrow and the menu belong to the UI.
//
// Adding a screen: a class derived from Screen in src/ui/screens/, then MANTIS_SCREEN(ClassName);
// in its .cpp. The logic stays in the tool (src/tools/), the screen only shows it, so the tools
// also build for boards without a display. See docs/ui.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "ui/gfx.h"

namespace mantis::ui {

class Screen {
public:
    virtual ~Screen() = default;

    virtual const char* title() const = 0;                     // menu
    virtual const char* subtitle() const { return ""; }        // second line in the menu
    virtual const char* shortTitle() const { return title(); } // status bar, next to the clock
    // The menu has up to three levels: interface, function, tool. `group()` is the interface
    // ("Wi-Fi", "Bluetooth", "Ethernet", "System"); `section()` is the function inside it ("Scan",
    // "Attack", "Defense", or "" for none). An interface with one function shows its tools directly.
    virtual const char* group() const { return "System"; }
    virtual const char* section() const { return ""; }
    // Icon name for the menu (see ui/draw.h icon()).
    virtual const char* icon() const { return "info"; }
    virtual uint32_t requiredCaps() const { return 0; }  // hal::Cap bits
    virtual uint16_t order() const { return 100; }       // position in the menu, smaller first

    // Called when the screen opens, and when it closes (back to the menu).
    virtual void enter() {}
    virtual void leave() {}
    // Draws the whole content area.
    virtual void draw(Gfx& g, const Rect& area) = 0;
    // Called about ten times a second while open: true asks for draw() again.
    virtual bool update() { return false; }
    // A tap inside the content area: true asks for draw() again.
    virtual bool tap(int16_t x, int16_t y, const Rect& area) {
        (void)x;
        (void)y;
        (void)area;
        return false;
    }
    // True to go back to the menu (a screen that does one thing and ends).
    virtual bool finished() const { return false; }
};

namespace screens {
bool add(Screen* screen);
int count();
Screen* at(int index);
}  // namespace screens

}  // namespace mantis::ui

#define MANTIS_SCREEN(Type)                                                                 \
    namespace {                                                                             \
    Type s_screen_instance_##Type;                                                          \
    [[maybe_unused]] const bool s_screen_registered_##Type =                                \
        ::mantis::ui::screens::add(&s_screen_instance_##Type);                              \
    }
