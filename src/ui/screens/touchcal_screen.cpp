// Mantis - screen "Touch calibration": asks to touch the four corners, saves, goes back.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "hal/hal.h"
#include "ui/display.h"
#include "ui/screen.h"

namespace mantis::ui {

namespace {

class TouchCalScreen : public Screen {
public:
    const char* title() const override { return "Touch calibration"; }
    const char* subtitle() const override {
        return display::touchCalibrated() ? "Align touch and screen" : "Not calibrated yet";
    }
    uint32_t requiredCaps() const override { return hal::CapTouch; }
    const char* icon() const override { return "touch"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Display"; }
    bool listed() const override { return false; }  // not in the menu; opened by a button on Display
    uint16_t order() const override { return 30; }

    void enter() override {
        display::calibrateTouch();  // blocks until the four corners are touched
        done_ = true;
    }
    void draw(Gfx&, const Rect&) override {}
    bool finished() const override { return done_; }

private:
    bool done_ = false;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::TouchCalScreen;
MANTIS_SCREEN(TouchCalScreen)

#endif  // MANTIS_HAS_DISPLAY
