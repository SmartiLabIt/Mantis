// Mantis - screen "Trackers": Bluetooth trackers that may be travelling with you.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/tracker/tracker.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

uint16_t severityColour(tracker::Level l) {
    switch (tracker::severity(l)) {
        case 2: return theme::kError;
        case 1: return theme::kWarning;
        default: return theme::kCyan;
    }
}

class TrackerScreen : public Screen {
public:
    const char* title() const override { return "Trackers"; }
    const char* subtitle() const override { return "Bluetooth trackers that may follow you"; }
    uint32_t requiredCaps() const override { return hal::CapBle; }
    const char* group() const override { return "Bluetooth"; }
    const char* section() const override { return "Defense"; }
    const char* icon() const override { return "locate"; }
    uint16_t order() const override { return 210; }

    void enter() override {
        detail_ = false;
        list_.reset();
        tracker::start();
        tracker::refresh();
    }
    void leave() override { tracker::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 1500) return false;
        lastDraw_ = now;
        tracker::refresh();
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (detail_) drawDetail(g, area);
        else drawList(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (detail_) {
            detail_ = false;
            return true;
        }
        const int n = tracker::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
            if (tracker::running()) tracker::stop();
            else tracker::start();
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0 || i >= n) return false;
        selected_ = i;
        detail_ = true;
        return true;
    }

private:
    void drawList(Gfx& g) {
        const int n = tracker::count();
        list_.clamp(n);
        const int concern = tracker::concernCount();
        const Rect& h = list_.header();
        char text[64];
        snprintf(text, sizeof(text), "%s  %d tracker%s, %d to check", tracker::running() ? "Watching..." : "Paused", n,
                 n == 1 ? "" : "s", concern);
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(n == 0 ? (tracker::running() ? theme::kText : theme::kTextDim)
                              : concern > 0 ? theme::kWarning : theme::kCyan);
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g,
                          tracker::running()
                              ? "No trackers nearby. One away from its owner that stays a while is worth a look."
                              : "No trackers nearby.",
                          r.x + 8, r.y + 8, static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), tracker::entry(list_.first() + v));
        }

        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), tracker::running() ? "Stop" : "Scan");
    }

    void drawRow(Gfx& g, const Rect& r, const tracker::Entry& e) {
        const uint16_t col = severityColour(e.level);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(col);
        draw::fitted(g, e.family, r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 62));

        char text[56];
        snprintf(text, sizeof(text), "%s%s", tracker::levelText(e.level), e.separated ? ", away from owner" : "");
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, text, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 62));

        snprintf(text, sizeof(text), "%d", e.rssi);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(col);
        g.drawString(text, r.x + r.w - 4, r.y + 20);
        draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), e.rssi, false);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        if (selected_ < 0 || selected_ >= tracker::count()) {
            detail_ = false;
            drawList(g);
            return;
        }
        const tracker::Entry& e = tracker::entry(selected_);
        const int16_t x = 12;
        int16_t y = area.y + 10;
        g.setFont(theme::kFontBold);
        g.setTextColor(severityColour(e.level));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, e.family, x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 24;
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, tracker::levelText(e.level), x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 24;

        constexpr int16_t kStep = 21;
        char v[48];
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", e.addr[0], e.addr[1], e.addr[2], e.addr[3], e.addr[4],
                 e.addr[5]);
        draw::keyValue(g, x, y, "Address", v);
        y += kStep;
        if (e.name[0]) {
            draw::keyValue(g, x, y, "Name", e.name);
            y += kStep;
        }
        draw::keyValue(g, x, y, "Owner", e.separated ? "away" : "present");
        y += kStep;
        const uint32_t s = e.presentMs / 1000;
        if (s < 120) snprintf(v, sizeof(v), "%lus", static_cast<unsigned long>(s));
        else snprintf(v, sizeof(v), "%lum %lus", static_cast<unsigned long>(s / 60), static_cast<unsigned long>(s % 60));
        draw::keyValue(g, x, y, "Around for", v);
        y += kStep;
        snprintf(v, sizeof(v), "%lu", static_cast<unsigned long>(e.heard));
        draw::keyValue(g, x, y, "Heard", v);
        y += kStep;
        snprintf(v, sizeof(v), "%d dBm", e.rssi);
        draw::keyValue(g, x, y, "Signal", v);

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        g.drawString("Tap to go back to the list", area.x + area.w / 2, area.y + area.h - 8);
    }

    ListLayout list_;
    bool detail_ = false;
    int selected_ = -1;
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::TrackerScreen;
MANTIS_SCREEN(TrackerScreen)

#endif  // MANTIS_HAS_DISPLAY
