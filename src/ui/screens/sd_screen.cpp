// Mantis - screen "SD card": what is on the card, mount and unmount.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <cstdio>

#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class SdScreen : public Screen {
public:
    const char* title() const override { return "SD card"; }
    const char* subtitle() const override { return sdcard::mounted() ? "Card ready" : "No card"; }
    uint32_t requiredCaps() const override { return hal::CapSdCard; }
    uint16_t order() const override { return 800; }

    void draw(Gfx& g, const Rect& area) override {
        const int16_t x = 12;
        int16_t y = area.y + 12;
        sdcard::Info i;
        if (sdcard::info(i)) {
            char v[40];
            draw::keyValue(g, x, y, "Type", i.type);
            y += 22;
            snprintf(v, sizeof(v), "%.1f GB", i.cardBytes / 1e9);
            draw::keyValue(g, x, y, "Card", v);
            y += 22;
            snprintf(v, sizeof(v), "%.2f GB", i.usedBytes / 1e9);
            draw::keyValue(g, x, y, "Used", v);
            y += 22;
            snprintf(v, sizeof(v), "%.2f GB", (i.totalBytes - i.usedBytes) / 1e9);
            draw::keyValue(g, x, y, "Free", v);
            y += 30;
            // usage bar
            const int16_t w = area.w - 2 * x;
            const int16_t used = i.totalBytes ? static_cast<int16_t>(w * (double)i.usedBytes / i.totalBytes) : 0;
            g.drawRect(x, y, w, 12, theme::kSeparator);
            g.fillRect(x + 1, y + 1, used > 2 ? used - 2 : 0, 10, theme::kAccent);
        } else {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("No card", x, y);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString("Insert a card formatted FAT32", x, y + 28);
            g.drawString("or exFAT, then tap Mount.", x, y + 46);
        }
        button_ = {x, static_cast<int16_t>(area.y + area.h - 56), static_cast<int16_t>(area.w - 2 * x), 40};
        g.drawRoundRect(button_.x, button_.y, button_.w, button_.h, 6, theme::kAccent);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(sdcard::mounted() ? "Unmount" : "Mount", button_.x + button_.w / 2,
                     button_.y + button_.h / 2);
    }

    bool tap(int16_t x, int16_t y, const Rect&) override {
        if (!button_.contains(x, y)) return false;
        if (sdcard::mounted()) {
            sdcard::unmount();
        } else {
            sdcard::mount();
        }
        return true;
    }

private:
    Rect button_ {0, 0, 0, 0};
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::SdScreen;
MANTIS_SCREEN(SdScreen)

#endif  // MANTIS_HAS_DISPLAY
