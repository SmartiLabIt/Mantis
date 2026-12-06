// Mantis - screen "Flipper": Flipper Zero devices advertising over Bluetooth LE.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/flipper/flipper.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class FlipperScreen : public Screen {
public:
    const char* title() const override { return "Flipper"; }
    const char* subtitle() const override { return "Flipper Zero devices nearby"; }
    uint32_t requiredCaps() const override { return hal::CapBle; }
    const char* group() const override { return "Bluetooth"; }
    const char* section() const override { return "Defense"; }
    const char* icon() const override { return "search"; }
    uint16_t order() const override { return 220; }

    void enter() override {
        detail_ = false;
        list_.reset();
        flipper::start();
        flipper::refresh();
    }
    void leave() override { flipper::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 1500) return false;
        lastDraw_ = now;
        flipper::refresh();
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
        const int n = flipper::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
            if (flipper::running()) flipper::stop();
            else flipper::start();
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
        const int n = flipper::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        char text[48];
        snprintf(text, sizeof(text), "%s  %d Flipper%s", flipper::running() ? "Watching..." : "Paused", n,
                 n == 1 ? "" : "s");
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(n == 0 ? (flipper::running() ? theme::kText : theme::kTextDim) : theme::kWarning);
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g,
                          flipper::running()
                              ? "No Flipper nearby. A Flipper is seen only while its Bluetooth is on."
                              : "No Flipper nearby.",
                          r.x + 8, r.y + 8, static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), flipper::unit(list_.first() + v));
        }

        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), flipper::running() ? "Stop" : "Scan");
    }

    void drawRow(Gfx& g, const Rect& r, const flipper::Unit& u) {
        char text[32];
        snprintf(text, sizeof(text), "Flipper %s", u.name);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kWarning);
        draw::fitted(g, text, r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 62));

        snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", u.addr[0], u.addr[1], u.addr[2], u.addr[3],
                 u.addr[4], u.addr[5]);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, text, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 62));

        snprintf(text, sizeof(text), "%d", u.rssi);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(theme::kText);
        g.drawString(text, r.x + r.w - 4, r.y + 20);
        draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), u.rssi, false);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        if (selected_ < 0 || selected_ >= flipper::count()) {
            detail_ = false;
            drawList(g);
            return;
        }
        const flipper::Unit& u = flipper::unit(selected_);
        const int16_t x = 12;
        int16_t y = area.y + 10;
        char v[32];
        snprintf(v, sizeof(v), "Flipper %s", u.name);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kWarning);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, v, x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 28;

        constexpr int16_t kStep = 21;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", u.addr[0], u.addr[1], u.addr[2], u.addr[3], u.addr[4],
                 u.addr[5]);
        draw::keyValue(g, x, y, "Address", v);
        y += kStep;
        if (u.name[0]) {
            draw::keyValue(g, x, y, "Name", u.name);
            y += kStep;
        }
        snprintf(v, sizeof(v), "%d dBm", u.rssi);
        draw::keyValue(g, x, y, "Signal", v);
        y += kStep;
        const uint32_t s = u.presentMs / 1000;
        if (s < 120) snprintf(v, sizeof(v), "%lus", static_cast<unsigned long>(s));
        else snprintf(v, sizeof(v), "%lum %lus", static_cast<unsigned long>(s / 60), static_cast<unsigned long>(s % 60));
        draw::keyValue(g, x, y, "Around for", v);
        y += kStep;
        snprintf(v, sizeof(v), "%lu", static_cast<unsigned long>(u.heard));
        draw::keyValue(g, x, y, "Heard", v);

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

using mantis::ui::FlipperScreen;
MANTIS_SCREEN(FlipperScreen)

#endif  // MANTIS_HAS_DISPLAY
