// Mantis - screen "WPS": the access points that leave Wi-Fi Protected Setup on.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/link/link.h"
#include "tools/wifiscan/wifiscan.h"
#include "tools/wps/wps.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class WpsScreen : public Screen {
public:
    const char* title() const override { return "WPS"; }
    const char* subtitle() const override { return "Access points with WPS on"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "wifi"; }
    uint16_t order() const override { return 180; }

    void enter() override {
        detail_ = false;
        list_.reset();
        if (c5::available()) c5::requestWifi();  // wps is a view over the scan - fill it from the C5
        else wps::start();
        wps::refresh();
    }
    void leave() override { wps::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < (c5::scanning() ? 150u : 1500u)) return false;
        lastDraw_ = now;
        wps::refresh();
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
        const int n = wps::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (c5::scanning()) return true;  // scan in flight: Scan and row-select are disabled
        if (list_.button(2, 3).contains(x, y)) {
            if (c5::available()) c5::requestWifi();  // re-scan on the C5
            else if (wps::running()) wps::stop();
            else wps::start();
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
        const int n = wps::count();
        const bool c5on = c5::available();
        list_.clamp(n);
        const Rect& h = list_.header();
        char text[48];
        snprintf(text, sizeof(text), "%s  %d with WPS on",
                 c5on ? "C5 radio" : wps::running() ? "Scanning..." : "Paused", n);
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(n > 0 ? theme::kWarning : (c5on || wps::running() ? theme::kText : theme::kTextDim));
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g,
                          (c5on || wps::running())
                              ? "No access points with WPS on. WPS (its PIN above all) is a known weak "
                                "point worth knowing about."
                              : "Paused. Run a scan to list the access points that leave WPS on.",
                          r.x + 8, r.y + 8, static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), wps::at(list_.first() + v));
        }

        if (c5::scanning()) draw::busySpinner(g, list_.header());
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), wps::running() ? "Stop" : "Scan", !c5::scanning());
    }

    void drawRow(Gfx& g, const Rect& r, const wps::Ap& a) {
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kWarning);
        draw::fitted(g, a.ssid[0] ? a.ssid : "(hidden)", r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 62));

        char text[40];
        snprintf(text, sizeof(text), "%s  ch %u", wifiscan::authName(a.auth), a.channel);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, text, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 62));

        snprintf(text, sizeof(text), "%d", a.rssi);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(theme::kText);
        g.drawString(text, r.x + r.w - 4, r.y + 20);
        draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), a.rssi, false);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        if (selected_ < 0 || selected_ >= wps::count()) {
            detail_ = false;
            drawList(g);
            return;
        }
        const wps::Ap& a = wps::at(selected_);
        const int16_t x = 12;
        int16_t y = area.y + 10;
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kWarning);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, a.ssid[0] ? a.ssid : "(hidden)", x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 28;

        constexpr int16_t kStep = 21;
        char v[48];
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", a.bssid[0], a.bssid[1], a.bssid[2], a.bssid[3],
                 a.bssid[4], a.bssid[5]);
        draw::keyValue(g, x, y, "BSSID", v);
        y += kStep;
        draw::keyValue(g, x, y, "Security", wifiscan::authName(a.auth));
        y += kStep;
        snprintf(v, sizeof(v), "%u", a.channel);
        draw::keyValue(g, x, y, "Channel", v);
        y += kStep;
        snprintf(v, sizeof(v), "%d dBm", a.rssi);
        draw::keyValue(g, x, y, "Signal", v);
        y += kStep + 6;

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        y = draw::wrapped(g, "WPS is on. Turn off its PIN method on your own router; it is the weak part.", x, y,
                          static_cast<int16_t>(area.w - 2 * x), 16);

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

using mantis::ui::WpsScreen;
MANTIS_SCREEN(WpsScreen)

#endif  // MANTIS_HAS_DISPLAY
