// Mantis - screen "BLE Spam": Bluetooth LE advertisement spam floods, by vendor family.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/blespam/blespam.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

uint16_t severityColour(blespam::Level l) {
    switch (blespam::severity(l)) {
        case 2: return theme::kError;
        case 1: return theme::kWarning;
        default: return theme::kTextDim;
    }
}

class BleSpamScreen : public Screen {
public:
    const char* title() const override { return "BLE Spam"; }
    const char* subtitle() const override { return "Bluetooth pop-up spam floods"; }
    uint32_t requiredCaps() const override { return hal::CapBle; }
    const char* group() const override { return "Bluetooth"; }
    const char* section() const override { return "Defense"; }
    const char* icon() const override { return "shield"; }
    uint16_t order() const override { return 230; }

    void enter() override {
        blespam::start();
        blespam::refresh();
    }
    void leave() override { blespam::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 1000) return false;
        lastDraw_ = now;
        worst_ = blespam::refresh();
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        // Header: the worst level across the families.
        const char* banner = worst_ >= 2 ? "BLE SPAM FLOOD" : worst_ == 1 ? "Possible BLE spam" : "No BLE spam";
        const uint16_t bannerCol = worst_ >= 2 ? theme::kError : worst_ == 1 ? theme::kWarning
                                   : blespam::running() ? theme::kText : theme::kTextDim;
        g.setFont(theme::kFontBold);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(bannerCol);
        g.drawString(banner, area.x + 10, area.y + 8);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString(blespam::running() ? "Watching..." : "Paused", area.x + 10, area.y + 32);

        // One row per vendor family.
        int16_t y = area.y + 56;
        const int16_t rowH = 34;
        for (int i = 0; i < blespam::kinds(); ++i) {
            const blespam::Kind k = blespam::kindAt(i);
            const int count = blespam::countFor(k);
            const blespam::Level lvl = blespam::levelFor(k);
            const uint16_t col = severityColour(lvl);

            g.setFont(theme::kFontBold);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            g.setTextColor(blespam::severity(lvl) > 0 ? col : theme::kText);
            draw::fitted(g, blespam::kindName(k), area.x + 12, y + rowH / 2, 128);  // leave room for a 2-digit count

            char n[24];
            snprintf(n, sizeof(n), "%d", count);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.setTextColor(col);
            g.drawString(n, area.x + area.w - 70, y + rowH / 2);

            g.setFont(theme::kFontSmall);
            g.setTextColor(col);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.drawString(blespam::levelName(lvl), area.x + area.w - 12, y + rowH / 2);

            g.drawFastHLine(area.x + 8, y + rowH - 1, area.w - 16, theme::kSeparator);
            y += rowH;
        }

        button_ = Rect{static_cast<int16_t>(area.x + area.w / 2 - 55), static_cast<int16_t>(area.y + area.h - 44), 110,
                       36};
        draw::button(g, button_, blespam::running() ? "Stop" : "Scan");
    }

    bool tap(int16_t x, int16_t y, const Rect&) override {
        if (button_.contains(x, y)) {
            if (blespam::running()) blespam::stop();
            else blespam::start();
            return true;
        }
        return false;
    }

private:
    uint32_t lastDraw_ = 0;
    int worst_ = 0;
    Rect button_ {0, 0, 0, 0};
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::BleSpamScreen;
MANTIS_SCREEN(BleSpamScreen)

#endif  // MANTIS_HAS_DISPLAY
