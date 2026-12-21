// Mantis - screen "Display": backlight brightness and the panel settings.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "ui/display.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/ui.h"  // openScreenTitled, to launch Touch calibration from a button

namespace mantis::ui {

namespace {

class DisplayScreen : public Screen {
public:
    const char* title() const override { return "Display"; }
    const char* subtitle() const override { return "Brightness, panel and touch"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Display"; }
    const char* icon() const override { return "system"; }
    uint16_t order() const override { return 180; }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(area.y + 10);

        // Brightness, big, with a bar.
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Brightness", x, y);
        char v[8];
        snprintf(v, sizeof(v), "%u%%", display::brightness());
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(v, static_cast<int16_t>(area.w - x), y);
        y += 26;
        const int16_t bw = static_cast<int16_t>(area.w - 2 * x);
        g.drawRoundRect(x, y, bw, 14, 4, theme::kSeparator);
        const int16_t fill = static_cast<int16_t>((bw - 4) * display::brightness() / 100);
        g.fillRoundRect(x + 2, y + 2, fill < 1 ? 1 : fill, 10, 3, theme::kAccent);
        y += 28;

        g.drawFastHLine(x, y, bw, theme::kSeparator);
        y += 8;

        constexpr int16_t kStep = 21;
        snprintf(v, sizeof(v), "%dx%d", display::width(), display::height());
        draw::keyValue(g, x, y, "Resolution", v);
        y += kStep;
        snprintf(v, sizeof(v), "%lu MHz", static_cast<unsigned long>(display::clock() / 1000000));
        draw::keyValue(g, x, y, "SPI clock", v);
        y += kStep;
        draw::keyValue(g, x, y, "Touch", display::touchCalibrated() ? "calibrated" : "not calibrated");
        y += kStep;
        snprintf(v, sizeof(v), "%lu", static_cast<unsigned long>(display::touchCount()));
        draw::keyValue(g, x, y, "Touches", v);

        draw::button(g, list_.button(0, 2), "- 10%");
        draw::button(g, list_.button(1, 2), "+ 10%");
        draw::button(g, calibButton(area), "Calibrate touch");
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        int b = display::brightness();
        if (list_.button(0, 2).contains(x, y)) {
            b = b - 10 < 10 ? 10 : b - 10;  // never below 10% (the screen must stay visible)
            display::setBrightness(static_cast<uint8_t>(b));
            return true;
        }
        if (list_.button(1, 2).contains(x, y)) {
            b = b + 10 > 100 ? 100 : b + 10;
            display::setBrightness(static_cast<uint8_t>(b));
            return true;
        }
        if (calibButton(area).contains(x, y)) {
            openScreenTitled("Touch calibration");  // runs calibration, then returns to the menu
            return true;
        }
        return false;
    }

private:
    // Full-width button below the panel info, above the brightness footer buttons.
    static Rect calibButton(const Rect& area) {
        const int16_t bx = 12;
        const int16_t bw = static_cast<int16_t>(area.w - 2 * bx);
        return {bx, static_cast<int16_t>(area.y + area.h - 86), bw, 30};
    }
    ListLayout list_;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::DisplayScreen;
MANTIS_SCREEN(DisplayScreen)

#endif  // MANTIS_HAS_DISPLAY
