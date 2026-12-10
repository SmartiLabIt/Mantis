// Mantis - screen "I2C bus": the devices that answer on the I2C bus.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "drivers/i2c.h"
#include "hal/hal.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class I2cScreen : public Screen {
public:
    const char* title() const override { return "I2C bus"; }
    const char* subtitle() const override { return "Devices on the bus"; }
    uint32_t requiredCaps() const override { return hal::CapI2c; }
    const char* section() const override { return "I2C bus"; }  // a single-tool function: opens directly
    const char* icon() const override { return "device"; }
    uint16_t order() const override { return 30; }

    void enter() override { scan(); }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(area.y + 10);
        const hal::I2cPins& p = hal::board().i2c;

        char head[40];
        snprintf(head, sizeof(head), "SDA %d  SCL %d", p.sda, p.scl);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(head, x, y);
        snprintf(head, sizeof(head), "%d device%s", count_, count_ == 1 ? "" : "s");
        g.setTextColor(count_ > 0 ? theme::kText : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(head, static_cast<int16_t>(area.w - x), y);
        y += 20;
        g.drawFastHLine(x, y, static_cast<int16_t>(area.w - 2 * x), theme::kSeparator);
        y += 8;

        if (count_ == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "No device answers. Check SDA, SCL, the 3V3 supply and GND, then tap Scan.",
                          x, y, static_cast<int16_t>(area.w - 2 * x), 18);
        } else {
            const int16_t bottom = static_cast<int16_t>(list_.footer().y - 4);
            for (int i = 0; i < count_ && y + 20 <= bottom; ++i) {
                char addr[8];
                snprintf(addr, sizeof(addr), "0x%02X", found_[i]);
                g.setFont(theme::kFontBold);
                g.setTextColor(theme::kAccent);
                g.setTextDatum(lgfx::textdatum_t::top_left);
                g.drawString(addr, x, y);
                const char* name = i2c::knownDevice(found_[i]);
                g.setFont(theme::kFontSmall);
                g.setTextColor(theme::kText);
                draw::fitted(g, name[0] ? name : "unknown device", x + 60, y,
                             static_cast<int16_t>(area.w - 2 * x - 60));
                y += 20;
            }
        }
        draw::button(g, list_.button(0, 1), "Scan");
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (list_.button(0, 1).contains(x, y)) {
            scan();
            return true;
        }
        return false;
    }

private:
    void scan() { count_ = i2c::scan(found_, static_cast<int>(sizeof(found_))); }

    ListLayout list_;
    uint8_t found_[32];
    int count_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::I2cScreen;
MANTIS_SCREEN(I2cScreen)

#endif  // MANTIS_HAS_DISPLAY
