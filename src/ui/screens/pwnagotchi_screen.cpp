// Mantis - screen "Pwnagotchi": units that advertise themselves as handshake hunters.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/pwnagotchi/pwnagotchi.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kFreshMs = 30000;  // heard within the last 30 s

bool fresh(const pwnagotchi::Peers::Peer& p) { return millis() - p.lastSeenMs < kFreshMs; }

void agoText(uint32_t sinceMs, char* buf, size_t size) {
    const uint32_t s = (millis() - sinceMs) / 1000;
    if (s < 60) snprintf(buf, size, "%lus ago", static_cast<unsigned long>(s));
    else if (s < 3600) snprintf(buf, size, "%lum ago", static_cast<unsigned long>(s / 60));
    else snprintf(buf, size, "%luh ago", static_cast<unsigned long>(s / 3600));
}

class PwnagotchiScreen : public Screen {
public:
    const char* title() const override { return "Pwnagotchi"; }
    const char* subtitle() const override { return "Handshake-hunting units nearby"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Defense"; }
    const char* icon() const override { return "device"; }
    uint16_t order() const override { return 530; }

    void enter() override {
        detail_ = false;
        list_.reset();
        pwnagotchi::start();
    }
    void leave() override { pwnagotchi::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 1000) return false;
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
        const int n = pwnagotchi::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
            if (pwnagotchi::running()) pwnagotchi::stop();
            else pwnagotchi::start();
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0) return false;
        memcpy(selected_, pwnagotchi::peer(i).mac, 6);
        detail_ = true;
        return true;
    }

private:
    const pwnagotchi::Peers::Peer* find() const {
        for (int i = 0; i < pwnagotchi::count(); ++i) {
            if (memcmp(pwnagotchi::peer(i).mac, selected_, 6) == 0) return &pwnagotchi::peer(i);
        }
        return nullptr;
    }

    void drawList(Gfx& g) {
        const int n = pwnagotchi::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        int here = 0;
        for (int i = 0; i < n; ++i) here += fresh(pwnagotchi::peer(i)) ? 1 : 0;
        char text[64];
        snprintf(text, sizeof(text), "%s  %d unit%s", pwnagotchi::running() ? "Listening..." : "Paused", here,
                 here == 1 ? "" : "s");
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(n == 0 ? (pwnagotchi::running() ? theme::kText : theme::kTextDim)
                              : here > 0 ? theme::kWarning : theme::kTextDim);
        g.drawString(text, h.x + 8, h.y + h.h / 2);

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g,
                          pwnagotchi::running()
                              ? "Listening for Pwnagotchi beacons. A unit here is capturing WPA handshakes."
                              : "None heard yet.",
                          r.x + 8, r.y + 8, static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), pwnagotchi::peer(list_.first() + v));
        }

        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), pwnagotchi::running() ? "Stop" : "Scan");
    }

    void drawRow(Gfx& g, const Rect& r, const pwnagotchi::Peers::Peer& p) {
        const bool now = fresh(p);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(now ? theme::kWarning : theme::kTextFaint);
        draw::fitted(g, p.name[0] ? p.name : "(unnamed)", r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 62));

        char text[48];
        snprintf(text, sizeof(text), "pwnd %lu  v%s", static_cast<unsigned long>(p.pwndTot),
                 p.version[0] ? p.version : "?");
        g.setFont(theme::kFontSmall);
        g.setTextColor(now ? theme::kTextDim : theme::kTextFaint);
        draw::fitted(g, text, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 62));

        snprintf(text, sizeof(text), "%d", p.rssi);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(now ? theme::kText : theme::kTextFaint);
        g.drawString(text, r.x + r.w - 4, r.y + 20);
        draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), p.rssi, !now);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        const pwnagotchi::Peers::Peer* p = find();
        if (p == nullptr) {
            detail_ = false;
            drawList(g);
            return;
        }
        const int16_t x = 12;
        int16_t y = area.y + 10;
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kWarning);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, p->name[0] ? p->name : "(unnamed)", x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 26;

        constexpr int16_t kStep = 21;
        char v[48];
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", p->mac[0], p->mac[1], p->mac[2], p->mac[3], p->mac[4],
                 p->mac[5]);
        draw::keyValue(g, x, y, "Address", v);
        y += kStep;
        draw::keyValue(g, x, y, "Version", p->version[0] ? p->version : "?");
        y += kStep;
        snprintf(v, sizeof(v), "%lu total, %lu this run", static_cast<unsigned long>(p->pwndTot),
                 static_cast<unsigned long>(p->pwndRun));
        draw::keyValue(g, x, y, "Handshakes", v);
        y += kStep;
        snprintf(v, sizeof(v), "%d dBm", p->rssi);
        draw::keyValue(g, x, y, "Signal", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u", p->channel);
        draw::keyValue(g, x, y, "Channel", v);
        y += kStep;
        agoText(p->firstSeenMs, v, sizeof(v));
        draw::keyValue(g, x, y, "First seen", v);
        y += kStep;
        agoText(p->lastSeenMs, v, sizeof(v));
        draw::keyValue(g, x, y, "Last seen", v);

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        g.drawString("Tap to go back to the list", area.x + area.w / 2, area.y + area.h - 8);
    }

    ListLayout list_;
    bool detail_ = false;
    uint8_t selected_[6] = {};
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::PwnagotchiScreen;
MANTIS_SCREEN(PwnagotchiScreen)

#endif  // MANTIS_HAS_DISPLAY
