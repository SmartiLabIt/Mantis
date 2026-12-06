// Mantis - screen "Honeypot": a decoy access point that logs who connects.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/honeypot/honeypot.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class HoneypotScreen : public Screen {
public:
    const char* title() const override { return "Honeypot"; }
    const char* subtitle() const override { return "Decoy AP, logs who connects"; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Defense"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    uint16_t order() const override { return 200; }

    void leave() override { honeypot::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 1000) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        const bool on = honeypot::running();
        int16_t y = area.y + 12;
        draw::keyValue(g, 12, y, "State", on ? "running" : "stopped");
        y += 22;
        draw::keyValue(g, 12, y, "Decoy name", on ? honeypot::ssid() : "(off)");
        y += 22;
        char v[16];
        snprintf(v, sizeof(v), "%d", honeypot::count());
        draw::keyValue(g, 12, y, "Devices seen", v);
        y += 26;

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        y = draw::wrapped(g, "Its own name - copies no network. Serves no page and asks nothing.", 12, y,
                          static_cast<int16_t>(g.width() - 24), 16);
        y += 10;

        const int n = honeypot::count();
        list_.place({area.x, static_cast<int16_t>(y), area.w, static_cast<int16_t>(area.y + area.h - y - 48)});
        list_.clamp(n);
        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.drawString(on ? "Waiting for a device to connect..." : "Start it to catch connections.",
                         list_.row(0).x + 4, list_.row(0).y + 6);
        }
        for (int i = 0; i < list_.rows() && list_.first() + i < n; ++i) {
            drawClient(g, list_.row(i), honeypot::at(list_.first() + i));
        }

        actionButton_ = {12, static_cast<int16_t>(area.y + area.h - 46), static_cast<int16_t>(area.w - 24), 40};
        draw::button(g, actionButton_, on ? "Stop" : "Start decoy");
    }

    bool tap(int16_t x, int16_t y, const Rect&) override {
        if (!actionButton_.contains(x, y)) return false;
        if (honeypot::running()) honeypot::stop();
        else honeypot::start();
        return true;
    }

private:
    void drawClient(Gfx& g, const Rect& r, const honeypot::Client& c) {
        char mac[18];
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", c.mac[0], c.mac[1], c.mac[2], c.mac[3], c.mac[4],
                 c.mac[5]);
        g.setFont(theme::kFontBold);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kText);
        g.drawString(mac, r.x + 8, r.y + 4);
        char text[24];
        snprintf(text, sizeof(text), "%lu connect%s, %s", static_cast<unsigned long>(c.connects),
                 c.connects == 1 ? "" : "s", c.online ? "online" : "left");
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(c.online ? theme::kAccent : theme::kTextDim);
        g.drawString(text, r.x + r.w - 6, r.y + 6);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    ListLayout list_;
    Rect actionButton_ {0, 0, 0, 0};
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::HoneypotScreen;
MANTIS_SCREEN(HoneypotScreen)

#endif  // MANTIS_HAS_DISPLAY
