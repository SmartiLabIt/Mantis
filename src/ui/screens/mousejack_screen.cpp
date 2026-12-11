// Mantis - screen "Mousejack": wireless mouse/keyboard dongles detected on 2.4 GHz.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/mousejack/mousejack.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class MousejackScreen : public Screen {
public:
    const char* title() const override { return "Mousejack"; }
    const char* subtitle() const override { return "Wireless mouse/keyboard dongles (nRF24)"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return ""; }  // flat list with the other modules
    const char* icon() const override { return "device"; }
    uint32_t requiredCaps() const override { return hal::CapNrf24; }
    uint16_t order() const override { return 115; }

    void enter() override { mousejack::start(); }
    void leave() override { mousejack::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 400) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        const int16_t x = static_cast<int16_t>(a.x + 12);

        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Dongles found", x, static_cast<int16_t>(a.y + 8));

        if (!mousejack::present()) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kError);
            draw::fitted(g, "No radio on SPI (check wiring)", x, static_cast<int16_t>(a.y + a.h / 2),
                         static_cast<int16_t>(a.w - 24));
            return;
        }

        const mousejack::Registry& r = mousejack::registry();

        // Status line, right-aligned: the channel being listened on and the count.
        char head[28];
        snprintf(head, sizeof(head), "ch %u  -  %d found", mousejack::channel(), r.count());
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(head, static_cast<int16_t>(a.x + a.w - 12), static_cast<int16_t>(a.y + 12));

        int16_t y = static_cast<int16_t>(a.y + 34);
        const int16_t rowH = 22;
        const int maxRows = (a.h - 40) / rowH;
        char buf[40];
        for (int i = 0; i < r.count() && i < maxRows; ++i) {
            const mousejack::Device& d = r.at(i);
            snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X", d.address[0], d.address[1],
                     d.address[2], d.address[3], d.address[4]);
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(buf, x, y);
            snprintf(buf, sizeof(buf), "ch %u   %u pkt", d.channel, d.packets);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(buf, static_cast<int16_t>(a.x + a.w - 12), static_cast<int16_t>(y + 2));
            g.drawFastHLine(x, static_cast<int16_t>(y + rowH - 3), static_cast<int16_t>(a.w - 24),
                            theme::kSeparator);
            y = static_cast<int16_t>(y + rowH);
        }

        if (r.count() == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, "Scanning the band for dongles...", x, static_cast<int16_t>(a.y + 40),
                         static_cast<int16_t>(a.w - 24));
        }
    }

private:
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::MousejackScreen;
MANTIS_SCREEN(MousejackScreen)

#endif  // MANTIS_HAS_DISPLAY
