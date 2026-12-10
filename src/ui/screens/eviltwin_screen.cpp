// Mantis - screen "Evil Twin": access points that impersonate a network by its name.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/eviltwin/eviltwin.h"
#include "tools/link/link.h"
#include "tools/wifiscan/wifiscan.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

uint16_t severityColour(eviltwin::Reason r) {
    switch (eviltwin::severity(r)) {
        case 2: return theme::kError;
        case 1: return theme::kWarning;
        default: return theme::kCyan;
    }
}

class EvilTwinScreen : public Screen {
public:
    const char* title() const override { return "Evil Twin"; }
    const char* subtitle() const override { return "Access points faking a network name"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Defense"; }
    const char* icon() const override { return "shield"; }
    uint16_t order() const override { return 520; }

    void enter() override {
        detail_ = false;
        list_.reset();
        if (c5::available()) c5::requestWifi();  // the scan comes from the C5's radio
        else eviltwin::start();
        eviltwin::refresh();
    }
    void leave() override { eviltwin::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < (c5::scanning() ? 150u : 1500u)) return false;
        lastDraw_ = now;
        eviltwin::refresh();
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
        const int n = eviltwin::findingCount();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (c5::scanning()) return true;  // scan in flight: Scan and row-select are disabled
        if (list_.button(2, 3).contains(x, y)) {
            if (c5::available()) c5::requestWifi();  // re-scan on the C5
            else if (eviltwin::running()) eviltwin::stop();
            else eviltwin::start();
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0) return false;
        selected_ = i;
        detail_ = true;
        return true;
    }

private:
    void drawHeader(Gfx& g, const char* text, uint16_t colour) {
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(colour);
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
    }

    void drawList(Gfx& g) {
        const int n = eviltwin::findingCount();
        const bool live = eviltwin::running() || c5::available();  // the C5 scans on request
        list_.clamp(n);
        int worst = 0;
        for (int i = 0; i < n; ++i) {
            const int s = eviltwin::severity(eviltwin::finding(i).reason);
            if (s > worst) worst = s;
        }
        char text[64];
        snprintf(text, sizeof(text), "%s  %d suspect%s", live ? "Watching..." : "Paused", n,
                 n == 1 ? "" : "s");
        drawHeader(g, text, n == 0 ? (live ? theme::kText : theme::kTextDim)
                                   : worst >= 2 ? theme::kError : theme::kWarning);

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g,
                          live
                              ? "No evil twins. The same name with weaker or open security is a copy."
                              : "No evil twins.",
                          r.x + 8, r.y + 8, static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), eviltwin::finding(list_.first() + v));
        }

        if (c5::scanning()) draw::busySpinner(g, list_.header());
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), eviltwin::running() ? "Stop" : "Scan", !c5::scanning());
    }

    void drawRow(Gfx& g, const Rect& r, const eviltwin::Finding& f) {
        const uint16_t col = severityColour(f.reason);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(col);
        draw::fitted(g, f.ssid[0] ? f.ssid : "(hidden)", r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 48));

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, eviltwin::reasonText(f.reason), r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 48));

        char tag[12];
        snprintf(tag, sizeof(tag), "x%u", f.count);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(col);
        g.drawString(tag, r.x + r.w - 6, r.y + 10);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        if (selected_ < 0 || selected_ >= eviltwin::findingCount()) {
            detail_ = false;
            drawList(g);
            return;
        }
        const eviltwin::Finding& f = eviltwin::finding(selected_);
        const int16_t x = 12;
        int16_t y = area.y + 10;
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(severityColour(f.reason));
        draw::fitted(g, f.ssid[0] ? f.ssid : "(hidden)", x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 24;
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, eviltwin::reasonText(f.reason), x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 24;

        constexpr int16_t kStep = 21;
        char v[48];
        snprintf(v, sizeof(v), "%u access points", f.count);
        draw::keyValue(g, x, y, "Same name", v);
        y += kStep + 4;

        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kError);
        g.drawString("Suspect", x, y);
        y += 20;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", f.suspectBssid[0], f.suspectBssid[1], f.suspectBssid[2],
                 f.suspectBssid[3], f.suspectBssid[4], f.suspectBssid[5]);
        draw::keyValue(g, x, y, "BSSID", v);
        y += kStep;
        snprintf(v, sizeof(v), "%s, ch %u, %d dBm", wifiscan::authName(f.suspectAuth), f.suspectChannel,
                 f.suspectRssi);
        draw::keyValue(g, x, y, "Security", v);
        y += kStep + 4;

        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.drawString("Other", x, y);
        y += 20;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", f.genuineBssid[0], f.genuineBssid[1], f.genuineBssid[2],
                 f.genuineBssid[3], f.genuineBssid[4], f.genuineBssid[5]);
        draw::keyValue(g, x, y, "BSSID", v);
        y += kStep;
        snprintf(v, sizeof(v), "%s, ch %u", wifiscan::authName(f.genuineAuth), f.genuineChannel);
        draw::keyValue(g, x, y, "Security", v);

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        g.drawString("Tap to go back", area.x + area.w / 2, area.y + area.h - 8);
    }

    ListLayout list_;
    bool detail_ = false;
    int selected_ = -1;
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::EvilTwinScreen;
MANTIS_SCREEN(EvilTwinScreen)

#endif  // MANTIS_HAS_DISPLAY
