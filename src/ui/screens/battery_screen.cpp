// Mantis - screen "Battery": the cell voltage and charge level.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "drivers/battery.h"
#include "hal/hal.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class BatteryScreen : public Screen {
public:
    const char* title() const override { return "Battery"; }
    const char* subtitle() const override { return "Voltage and charge"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Battery"; }  // its own entry under Modules
    const char* icon() const override { return "battery"; }
    uint16_t order() const override { return 170; }

    bool update() override {
        const uint32_t now = millis();
        if (now - last_ < 1000) return false;
        last_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        const battery::Reading r = battery::read();
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(area.y + 12);

        if (!r.present) {
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("No battery", x, y);
            y += 28;
            g.setFont(theme::kFontSmall);
            draw::wrapped(g, "No cell, or the divider is not wired. The console 'battery test' checks "
                             "the divider wiring without a multimeter.",
                          x, y, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }

        // A big percentage and a battery bar.
        char v[12];
        snprintf(v, sizeof(v), "%d%%", r.percent);
        uint16_t col = theme::kAccent;
        if (r.percent < 30) col = theme::kWarning;
        if (r.percent < 15) col = theme::kError;
        g.setFont(theme::kFontTitle);
        g.setTextColor(col);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(v, x, y);

        const int16_t bx = static_cast<int16_t>(area.w - x - 90);
        const int16_t by = static_cast<int16_t>(y + 4);
        g.drawRoundRect(bx, by, 80, 34, 4, theme::kText);
        g.fillRect(bx + 80, by + 10, 4, 14, theme::kText);
        const int16_t fw = static_cast<int16_t>(76 * (r.percent < 0 ? 0 : r.percent) / 100);
        if (fw > 0) g.fillRoundRect(bx + 2, by + 2, fw, 30, 3, col);
        y += 52;

        g.drawFastHLine(x, y, static_cast<int16_t>(area.w - 2 * x), theme::kSeparator);
        y += 10;
        constexpr int16_t kStep = 22;
        snprintf(v, sizeof(v), "%u.%02u V", r.millivolts / 1000, (r.millivolts % 1000) / 10);
        draw::keyValue(g, x, y, "Voltage", v);
        y += kStep;
        const hal::BoardDef& b = hal::board();
        snprintf(v, sizeof(v), "%d cell%s", b.battery.cells, b.battery.cells == 1 ? "" : "s in series");
        draw::keyValue(g, x, y, "Pack", v);
        y += kStep + 6;
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, "An estimate from the resting voltage - less exact while charging or under load.",
                      x, y, static_cast<int16_t>(area.w - 2 * x), 16);
    }

private:
    uint32_t last_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::BatteryScreen;
MANTIS_SCREEN(BatteryScreen)

#endif  // MANTIS_HAS_DISPLAY
