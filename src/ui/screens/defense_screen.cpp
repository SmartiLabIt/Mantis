// Mantis - screen "Threats": a security dashboard over the monitor's attack detection.
//
// Watches the air (the packet monitor, hopping) and shows the attacks it detects - evil twins,
// rogue access points, deauth floods, beacon floods - as a clear "is the air safe?" view.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/link/link.h"
#include "tools/monitor/monitor.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class DefenseScreen : public Screen {
public:
    const char* title() const override { return "Threats"; }
    const char* subtitle() const override { return "Attacks in the air around you"; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Defense"; }
    const char* icon() const override { return "shield"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    uint16_t order() const override { return 100; }

    void enter() override {
        monitor::hop();
        monitor::start();
    }
    void leave() override {
        if (!capture::running()) monitor::stop();
    }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 800) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        const int n = monitor::alertCount();

        // The status banner.
        const int16_t bh = 56;
        const bool recent = n > 0 && millis() - monitor::alert(0).at < 20000;
        const uint16_t col = n == 0 ? theme::kAccent : recent ? theme::kError : theme::kWarning;
        g.fillRoundRect(area.x + 8, area.y + 8, area.w - 16, bh, 8, theme::kPanel);
        draw::icon(g, "shield", static_cast<int16_t>(area.x + 36), static_cast<int16_t>(area.y + 8 + bh / 2), 14, col);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(col);
        char text[32];
        if (n == 0) snprintf(text, sizeof(text), "Air clear");
        else snprintf(text, sizeof(text), "%d threat%s", n, n == 1 ? "" : "s");
        g.drawString(text, area.x + 62, area.y + 8 + bh / 2 - 8);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        if (n == 0) snprintf(text, sizeof(text), "watching every channel");
        else snprintf(text, sizeof(text), "tap below for the details");
        g.drawString(text, area.x + 62, area.y + 8 + bh / 2 + 10);

        // The list of alerts, below the banner.
        const Rect listArea = {area.x, static_cast<int16_t>(area.y + bh + 14), area.w,
                               static_cast<int16_t>(area.h - bh - 14)};
        list_.place(listArea);
        list_.clamp(n);
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kTextDim);
        g.drawString(n == 0 ? "No attacks detected yet" : "Newest first", h.x + 8, h.y + h.h / 2);
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawAlert(g, list_.row(v), monitor::alert(list_.first() + v));
        }
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), "Clear", n > 0);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        const int16_t bh = 56;
        const Rect listArea = {area.x, static_cast<int16_t>(area.y + bh + 14), area.w,
                               static_cast<int16_t>(area.h - bh - 14)};
        list_.place(listArea);
        const int n = monitor::alertCount();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
            if (c5::available()) c5::monitorClearAlerts();  // also tells the C5 to drop its list
            else monitor::clearAlerts();
            return true;
        }
        return false;
    }

private:
    void drawAlert(Gfx& g, const Rect& r, const monitor::Alert& a) {
        char ago[16];
        agoText(a.at, ago, sizeof(ago));
        g.setFont(theme::kFontBold);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kWarning);
        char text[48];
        snprintf(text, sizeof(text), "%s, ch %u", monitor::alertName(a.kind), a.channel);
        draw::fitted(g, text, r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 70));
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(theme::kTextDim);
        g.drawString(ago, r.x + r.w - 4, r.y + 5);
        char line[128];
        monitor::describe(a, line, sizeof(line));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, line, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 16));
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    ListLayout list_;
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::DefenseScreen;
MANTIS_SCREEN(DefenseScreen)

#endif  // MANTIS_HAS_DISPLAY
