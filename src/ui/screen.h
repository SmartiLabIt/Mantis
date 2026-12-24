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
    // False to keep the screen out of the menu while still letting it be opened by name (e.g. Touch
    // calibration, reached from a button on the Display screen). Default: listed.
    virtual bool listed() const { return true; }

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
    // A navigation-key press (joystick), a mask of hal::Button bits. Return true when the screen
    // used it; the UI then only redraws (it does not also treat Back as "leave the screen"). Return
    // false to let the UI handle it (Back goes to the menu). Lets a screen be driven without touch -
    // e.g. the on-screen keyboard. Default: unused.
    virtual bool buttons(uint8_t fired) {
        (void)fired;
        return false;
    }
    // "Back" was asked (the status-bar arrow, or the Back key). Return true if the screen stepped
    // back within itself (closed a sub-view: a keyboard, a submenu, a picker); the UI then stays on
    // the screen. Return false to let the UI leave the screen to the menu. Default: leave. Lets a
    // screen with internal levels unwind one at a time instead of jumping straight to the menu.
    virtual bool back() { return false; }
    // The control the joystick focus ring starts on when the screen opens (its draw order; 0 = the first).
    virtual uint8_t initialFocus() const { return 0; }
    // True while the screen shows one of its internal levels (a detail view, a keyboard), where back()
    // unwinds inside the screen: the footer then says "back", not "return to menu".
    virtual bool subView() const { return false; }

    // True to go back to the menu (a screen that does one thing and ends).
    virtual bool finished() const { return false; }
};

namespace screens {
bool add(Screen* screen);
int count();
Screen* at(int index);
int dropped();  // screens refused because the registry was full (kMaxScreens)
}  // namespace screens

}  // namespace mantis::ui

#define MANTIS_SCREEN(Type)                                                                 \
    namespace {                                                                             \
    Type s_screen_instance_##Type;                                                          \
    [[maybe_unused]] const bool s_screen_registered_##Type =                                \
        ::mantis::ui::screens::add(&s_screen_instance_##Type);                              \
    }
