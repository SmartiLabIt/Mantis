// Mantis - screen "Hidden SSIDs": the hidden networks around and their revealed names.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/hidden/hidden.h"
#include "tools/link/link.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class HiddenScreen : public Screen {
public:
    const char* title() const override { return "Hidden SSIDs"; }
    const char* subtitle() const override { return "Hidden networks and their names"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "search"; }
    uint16_t order() const override { return 195; }

    void enter() override {
        detail_ = false;
        list_.reset();
        if (c5::available()) c5::requestHidden();  // the C5 is the Wi-Fi radio - ask it
        else hidden::start();
    }
    void leave() override { hidden::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < (c5::scanning() ? 150u : 1000u)) return false;
        lastDraw_ = now;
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
        const int n = hidden::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (c5::scanning()) return true;  // scan in flight: Scan and row-select are disabled
        if (list_.button(2, 3).contains(x, y)) {
            if (c5::available()) c5::requestHidden();  // re-scan on the C5
            else if (hidden::running()) hidden::stop();
            else hidden::start();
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
        const int n = hidden::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        char text[48];
        snprintf(text, sizeof(text), "%s  %d hidden, %d named",
                 c5::available() ? "C5 radio" : hidden::running() ? "Scanning..." : "Paused", n,
                 hidden::revealedCount());
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(hidden::revealedCount() > 0 ? theme::kAccent : (n > 0 ? theme::kText : theme::kTextDim));
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g,
                          "No hidden networks seen yet. A hidden name shows when a device probes it or joins it.",
                          r.x + 8, r.y + 8, static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), hidden::at(list_.first() + v));
        }

        if (c5::scanning()) draw::busySpinner(g, list_.header());
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), hidden::running() ? "Stop" : "Scan", !c5::scanning());
    }

    void drawRow(Gfx& g, const Rect& r, const hidden::Networks::Ap& a) {
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(a.revealed ? theme::kAccent : theme::kTextDim);
        draw::fitted(g, a.revealed ? a.ssid : "(hidden)", r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 16));

        char text[40];
        snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X  ch %u", a.bssid[0], a.bssid[1], a.bssid[2],
                 a.bssid[3], a.bssid[4], a.bssid[5], a.channel);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, text, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 16));
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        if (selected_ < 0 || selected_ >= hidden::count()) {
            detail_ = false;
            drawList(g);
            return;
        }
        const hidden::Networks::Ap& a = hidden::at(selected_);
        const int16_t x = 12;
        int16_t y = area.y + 10;
        g.setFont(theme::kFontBold);
        g.setTextColor(a.revealed ? theme::kAccent : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, a.revealed ? a.ssid : "(not revealed yet)", x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 28;

        constexpr int16_t kStep = 21;
        char v[48];
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", a.bssid[0], a.bssid[1], a.bssid[2], a.bssid[3],
                 a.bssid[4], a.bssid[5]);
        draw::keyValue(g, x, y, "BSSID", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u", a.channel);
        draw::keyValue(g, x, y, "Channel", v);
        y += kStep;
        draw::keyValue(g, x, y, "Name", a.revealed ? "revealed" : "still hidden");
        y += kStep + 6;

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::wrapped(g,
                      a.revealed ? "The name was seen in a probe response or an association request."
                                 : "The name will show when a device probes this network or joins it.",
                      x, y, static_cast<int16_t>(area.w - 2 * x), 16);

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

using mantis::ui::HiddenScreen;
MANTIS_SCREEN(HiddenScreen)

#endif  // MANTIS_HAS_DISPLAY
