// Mantis - screen "Power": restart the device, or power it off (deep sleep) to save the battery.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>
#include <esp_sleep.h>

#include "core/log.h"
#include "ui/display.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class PowerScreen : public Screen {
public:
    const char* title() const override { return "Power"; }
    const char* subtitle() const override { return "Restart or power off"; }
    const char* section() const override { return "Settings"; }
    const char* icon() const override { return "system"; }
    uint16_t order() const override { return 40; }

    void draw(Gfx& g, const Rect& area) override {
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(area.y + 14);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, "Restart reboots the device. Power off puts it in deep sleep to save the "
                         "battery - press the RESET button to wake it.",
                      x, y, static_cast<int16_t>(area.w - 2 * x), 18);

        draw::button(g, restartBtn(area), "Restart");
        drawCaption(g, restartBtn(area), "Reboot now");
        draw::button(g, powerBtn(area), "Power off");
        drawCaption(g, powerBtn(area), "Deep sleep - RESET to wake");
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
            display::setBrightness(0);  // backlight off
            delay(60);
            esp_deep_sleep_start();  // wakes on the RESET button
            return true;             // not reached
        }
        return false;
    }

private:
    Rect restartBtn(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + 78), static_cast<int16_t>(a.w - 24), 44};
    }
    Rect powerBtn(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + 160), static_cast<int16_t>(a.w - 24), 44};
    }
    void drawCaption(Gfx& g, const Rect& b, const char* text) {
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_center);
        g.drawString(text, static_cast<int16_t>(b.x + b.w / 2), static_cast<int16_t>(b.y + b.h + 4));
    }
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::PowerScreen;
MANTIS_SCREEN(PowerScreen)

#endif  // MANTIS_HAS_DISPLAY
