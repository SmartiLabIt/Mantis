// Mantis - screen "Signal": one access point's signal over time, as a line.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/link/link.h"
#include "tools/signal/signal.h"
#include "tools/wifiscan/wifiscan.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

uint16_t colourFor(int rssi) {
    if (rssi >= -55) return theme::kAccent;
    if (rssi >= -70) return theme::kWarning;
    return theme::kError;
}

class SignalScreen : public Screen {
public:
    const char* title() const override { return "Signal"; }
    const char* subtitle() const override { return "An access point's signal over time"; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "monitor"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    uint16_t order() const override { return 165; }

    void enter() override {
        watching_ = signal::running();
        if (!watching_) {
            list_.reset();
            if (c5::available()) c5::requestWifi();  // the pick list comes from the C5's radio
            else wifiscan::start();
        }
    }
    void leave() override {
        if (c5::available()) c5::trackStop();
        wifiscan::stop();
        signal::stop();
    }

    bool update() override {
        const uint32_t now = millis();
        const uint32_t period = watching_ ? 300 : (c5::scanning() ? 150 : 1000);
        if (now - lastDraw_ < period) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        if (watching_) drawGraph(g, area);
        else drawPick(g, area);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        if (watching_) return tapGraph(x, y, area);
        return tapPick(x, y, area);
    }

private:
    // ---- pick ---------------------------------------------------------------------------------

    void drawPick(Gfx& g, const Rect& area) {
        list_.place(area);
        const int n = wifiscan::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kText);
        draw::fitted(g, "Pick a network to watch", h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("Scanning...", list_.row(0).x + 8, list_.row(0).y + 8);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            const wifiscan::Network& net = wifiscan::at(list_.first() + v);
            const Rect r = list_.row(v);
            g.setFont(theme::kFontBold);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kText);
            draw::fitted(g, net.ssid[0] ? net.ssid : "(hidden)", r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 60));
            char t[24];
            snprintf(t, sizeof(t), "ch %u", net.channel);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString(t, r.x + 8, r.y + 20);
            snprintf(t, sizeof(t), "%d", net.rssi);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.setTextColor(theme::kText);
            g.drawString(t, r.x + r.w - 4, r.y + 20);
            draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), net.rssi, false);
            g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
        }
        if (c5::scanning()) draw::busySpinner(g, list_.header());
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), "Rescan", !c5::scanning());
    }

    bool tapPick(int16_t x, int16_t y, const Rect& area) {
        list_.place(area);
        const int n = wifiscan::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (c5::scanning()) return true;  // scan in flight: Rescan and row-select are disabled
        if (list_.button(2, 3).contains(x, y)) {
            if (c5::available()) {
                c5::requestWifi();
            } else {
                wifiscan::clear();
                wifiscan::start();
            }
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0) return false;
        const wifiscan::Network& net = wifiscan::at(i);
        wifiscan::stop();
        if (c5::available()) {
            signal::startRemote(net.bssid, net.channel, net.ssid);  // the C5 holds the radio
            c5::trackStart(net.bssid, net.channel);
        } else {
            signal::start(net.bssid, net.channel, net.ssid);
        }
        watching_ = true;
        return true;
    }

    // ---- graph --------------------------------------------------------------------------------

    Rect backButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 44), static_cast<int16_t>(a.w - 24), 34};
    }

    void drawGraph(Gfx& g, const Rect& a) {
        const signal::Track& t = signal::track();
        const int now = t.newest();
        const uint16_t col = signal::heard() ? colourFor(now) : theme::kTextDim;

        // Title and the current value.
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, signal::ssid()[0] ? signal::ssid() : "(hidden)", a.x + 10, a.y + 8,
                     static_cast<int16_t>(a.w - 110));
        char v[24];
        if (signal::heard()) snprintf(v, sizeof(v), "%d dBm", now);
        else snprintf(v, sizeof(v), "--");
        g.setTextColor(col);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(v, a.x + a.w - 10, a.y + 8);

        // Graph box, -90 dBm at the bottom to -30 at the top.
        const int16_t gx = static_cast<int16_t>(a.x + 8);
        const int16_t gw = static_cast<int16_t>(a.w - 16);
        const int16_t gTop = static_cast<int16_t>(a.y + 34);
        const int16_t gBot = static_cast<int16_t>(a.y + a.h - 78);
        const int16_t gh = static_cast<int16_t>(gBot - gTop);
        auto yFor = [&](int r) {
            int pct = (r + 90) * 100 / 60;
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            return static_cast<int16_t>(gBot - gh * pct / 100);
        };
        // Reference lines at -50 and -70 dBm.
        g.drawFastHLine(gx, yFor(-50), gw, theme::kSeparator);
        g.drawFastHLine(gx, yFor(-70), gw, theme::kSeparator);
        g.drawFastHLine(gx, gBot, gw, theme::kSeparator);

        const int n = t.count();
        int16_t prevX = -1, prevY = -1;
        for (int i = 0; i < n; ++i) {
            const int8_t r = t.at(i);
            const int16_t x = static_cast<int16_t>(gx + (n > 1 ? static_cast<int>(i) * gw / (n - 1) : 0));
            if (r == 0) {  // a gap: break the line
                prevX = -1;
                continue;
            }
            const int16_t y = yFor(r);
            if (prevX >= 0) g.drawLine(prevX, prevY, x, y, colourFor(r));
            else g.fillRect(x, static_cast<int16_t>(y - 1), 2, 2, colourFor(r));
            prevX = x;
            prevY = y;
        }

        // Stats.
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (t.heardCount() > 0) {
            snprintf(v, sizeof(v), "min %d   max %d", t.min(), t.max());
            draw::fitted(g, v, a.x + 10, static_cast<int16_t>(gBot + 6), static_cast<int16_t>(a.w - 20));
            snprintf(v, sizeof(v), "avg %d   ch %u   ~30 s", t.avg(), signal::channel());
        } else {
            draw::fitted(g, "searching...", a.x + 10, static_cast<int16_t>(gBot + 6), static_cast<int16_t>(a.w - 20));
            snprintf(v, sizeof(v), "ch %u", signal::channel());
        }
        draw::fitted(g, v, a.x + 10, static_cast<int16_t>(gBot + 24), static_cast<int16_t>(a.w - 20));

        draw::button(g, backButton(a), "Back to list");
    }

    bool tapGraph(int16_t x, int16_t y, const Rect& a) {
        if (!backButton(a).contains(x, y)) return false;
        if (c5::available()) c5::trackStop();
        signal::stop();
        watching_ = false;
        list_.reset();
        if (c5::available()) c5::requestWifi();
        else wifiscan::start();
        return true;
    }

    ListLayout list_;
    bool watching_ = false;
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::SignalScreen;
MANTIS_SCREEN(SignalScreen)

#endif  // MANTIS_HAS_DISPLAY
