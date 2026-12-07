// Mantis - screen "Power": restart, power off (deep sleep), and the auto-sleep timeout.
//
// Its own top-level entry in the main menu (not under System), so restart and power off are one tap
// away. The deep sleep and the auto-sleep setting live in ui/ui (so the loop can sleep on its own).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "core/log.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/ui.h"

namespace mantis::ui {

namespace {

class PowerScreen : public Screen {
public:
    const char* title() const override { return "Power"; }
    const char* subtitle() const override { return "Restart, power off, auto-off"; }
    const char* group() const override { return "Power"; }
    const char* icon() const override { return "battery"; }
    uint16_t order() const override { return 10; }

    void draw(Gfx& g, const Rect& area) override {
        const int16_t x = 12;
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, "Power off = deep sleep to save the battery. Tap the screen or RESET to wake.",
                      x, static_cast<int16_t>(area.y + 10), static_cast<int16_t>(area.w - 2 * x), 16);

        draw::button(g, restartBtn(area), "Restart");
        draw::button(g, powerBtn(area), "Power off");

        // Auto-off setting: a tappable row that cycles the timeout preset.
        const Rect a = autoBtn(area);
        g.drawRoundRect(a.x, a.y, a.w, a.h, 6, theme::kSeparator);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.drawString("Auto power off", a.x + 10, a.y + a.h / 2);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_right);
        g.drawString(sleepPresetLabel(sleepPreset()), a.x + a.w - 10, a.y + a.h / 2);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        if (restartBtn(area).contains(x, y)) {
            MLOGI("power", "restart from the screen");
            delay(60);
            ESP.restart();
            return true;
        }
        if (powerBtn(area).contains(x, y)) {
            MLOGI("power", "power off (deep sleep) from the screen");
            sleepNow();  // backlight off (not saved) + deep sleep; wakes on a touch or RESET
            return true;  // not reached
        }
        if (autoBtn(area).contains(x, y)) {
            cycleSleepPreset();
            return true;
        }
        return false;
    }

private:
    Rect restartBtn(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + 68), static_cast<int16_t>(a.w - 24), 42};
    }
    Rect powerBtn(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + 120), static_cast<int16_t>(a.w - 24), 42};
    }
    Rect autoBtn(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + 182), static_cast<int16_t>(a.w - 24), 38};
    }
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::PowerScreen;
MANTIS_SCREEN(PowerScreen)

#endif  // MANTIS_HAS_DISPLAY
