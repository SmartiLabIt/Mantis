// Mantis - the "Exclusion zones" panel, shared by the screens that record a GPS position (GPS, Wardrive,
// LoRa Logger): it lists the zones by name with their distance from you, says whether you are inside one,
// adds a zone around you (asking its name, e.g. "Home"), and renames or deletes the zone picked in the list
// (or the one you are in), or deletes them all. A new zone is centred where you are, so adding needs a GPS
// fix; renaming and deleting do not (a fix that comes and goes must not leave a zone stuck). The zones
// themselves live in tools/gps/zones.h.
//
// A screen owns a ZonesPanel and shows it as a sub-view: while it is open the screen draws it, feeds it
// its taps and joystick keys, and passes Back to it (back() closes the keyboard first, then the panel).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "ui/gfx.h"
#include "ui/keyboard.h"

namespace mantis::ui {

class ZonesPanel {
public:
    void open();
    void close() { open_ = false; typing_ = false; }
    bool isOpen() const { return open_; }
    bool typing() const { return open_ && typing_; }  // the name keyboard is up: hold the screen's redraws

    void draw(Gfx& g, const Rect& area);
    bool tap(int16_t x, int16_t y, const Rect& area);  // true: draw again
    bool back();                                       // true: handled (keyboard or panel closed)
    bool buttons(uint8_t fired);                       // joystick keys; true: used

private:
    struct Btns { Rect add, remove, rename, clear; };
    static Btns btns(const Rect& a);
    void say(const char* text);
    int target() const;  // the zone Delete / Rename act on, or -1
    void finishTyping(Keyboard::Result r);

    bool open_ = false;
    int selected_ = -1;          // the zone picked in the list, or -1
    bool typing_ = false;        // the keyboard is up, for a new zone's name or a rename
    int typingFor_ = -1;         // -1: naming a new zone; else the zone being renamed
    double newLat_ = 0, newLon_ = 0;  // where "Add here" was tapped (the fix may drop while typing)
    Keyboard kb_;
    uint32_t msgAt_ = 0;
    uint32_t clearArmedAt_ = 0;  // "Delete all" asks for a second tap within 3 s
    char msg_[48] = "";
};

}  // namespace mantis::ui
