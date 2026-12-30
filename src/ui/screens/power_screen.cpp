// Mantis - screen "Power": restart (both boards), stand by, and the auto-off timeout.
//
// Its own top-level entry in the main menu (not under System), so restart and stand by are one tap
// away. Stand by (light sleep, a tap wakes it) and the auto-off setting live in ui/ui, so the loop
// can stand by on its own when idle. A real power-off will be a physical switch on the battery.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "core/log.h"
#include "hal/hal.h"
#include "tools/link/link.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/ui.h"

namespace mantis::ui {

namespace {

class PowerScreen : public Screen {
public:
    const char* title() const override { return "Power"; }
    const char* subtitle() const override { return "Restart, stand by, auto-off"; }
    const char* group() const override { return "Power"; }
    const char* icon() const override { return "battery"; }
    uint16_t order() const override { return 10; }

    void draw(Gfx& g, const Rect& area) override {
        const int16_t x = 12;
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, "Restart reboots both boards, the C5 first. Stand By sleeps the device; a "
                         "tap wakes it.",
                      x, static_cast<int16_t>(area.y + 10), static_cast<int16_t>(area.w - 2 * x), 16);

        char label[32];
        snprintf(label, sizeof(label), "Auto-off: %s", sleepPresetLabel(sleepPreset()));
        draw::button(g, autoOffBtn(area), label);
        draw::button(g, restartBtn(area), "Restart");
        draw::button(g, standbyBtn(area), "Stand By");
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        if (autoOffBtn(area).contains(x, y)) {
            cycleSleepPreset();  // Never -> 5 -> 10 -> 30 -> 60 -> Never
            return true;
        }
        if (restartBtn(area).contains(x, y)) {
            MLOGI("power", "restart from the screen");
            if (c5::available()) {
                c5::restart();  // the C5 (slave) reboots first
                delay(150);     // ... then the S3 (master) follows, a step behind
            }
            hal::restart();  // the console's output out first (see hal::restart)
        }
        if (standbyBtn(area).contains(x, y)) {
            MLOGI("power", "stand by from the screen");
            standby();  // the whole device to light sleep; a tap wakes it (see ui::standby)
            return true;
        }
        return false;
    }

private:
    Rect autoOffBtn(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + 80), static_cast<int16_t>(a.w - 24), 40};
    }
    Rect restartBtn(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + 128), static_cast<int16_t>(a.w - 24), 44};
    }
    Rect standbyBtn(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + 180), static_cast<int16_t>(a.w - 24), 44};
    }
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::PowerScreen;
MANTIS_SCREEN(PowerScreen)

#endif  // MANTIS_HAS_DISPLAY
