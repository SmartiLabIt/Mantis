// Mantis - screen "ARP watch": detect an ARP man-in-the-middle on the wire.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/arpguard/arpguard.h"
#include "tools/ethernet/ethernet.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 4000;

class ArpGuardScreen : public Screen {
public:
    const char* title() const override { return "ARP watch"; }
    const char* subtitle() const override { return "Detect ARP spoofing"; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }
    const char* group() const override { return "Ethernet"; }
    const char* section() const override { return "Defense"; }
    const char* icon() const override { return "lan"; }
    uint16_t order() const override { return 10; }

    bool update() override {  // while it runs, and once more when it stops (a failure shows)
        const bool r = arpguard::running();
        const bool changed = r != wasRunning_;
        wasRunning_ = r;
        return r || changed;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        drawHeader(g);
        drawBody(g, area);
        drawFooter(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (list_.button(0, 2).contains(x, y)) {  // Start / Stop
            if (arpguard::running()) {
                arpguard::stop();
                note("Stopped");
            } else {
                char status[48] = "";
                arpguard::start(status, sizeof(status));
                note(status[0] ? status : "Watching");
            }
            return true;
        }
        if (list_.button(1, 2).contains(x, y)) {  // Clear
            arpguard::clear();
            note("Cleared");
            return true;
        }
        return false;
    }

private:
    void note(const char* s) {
        snprintf(message_, sizeof(message_), "%s", s);
        messageAt_ = millis();
    }

    void drawHeader(Gfx& g) {
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setTextColor(theme::kAccent);
            draw::fitted(g, message_, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
            return;
        }
        const int alerts = arpguard::alertCount();
        char text[40];
        if (arpguard::running()) {
            snprintf(text, sizeof(text), "Watching: %d binding%s", arpguard::bindingCount(),
                     arpguard::bindingCount() == 1 ? "" : "s");
            g.setTextColor(alerts > 0 ? theme::kError : theme::kText);
        } else {
            snprintf(text, sizeof(text), "%s", arpguard::problem()[0] ? arpguard::problem() : "Stopped");
            g.setTextColor(theme::kTextDim);
        }
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
    }

    void drawBody(Gfx& g, const Rect& area) {
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(list_.header().y + list_.header().h + 6);

        if (!arpguard::running() && arpguard::alertCount() == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "Tap Start to watch the wire for ARP spoofing: a known host changing MAC, "
                             "or one MAC answering for several. Run it on a "
                             "second device to catch a man-in-the-middle.",
                          x, y, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }

        arpguard::Alert a[8];
        const int n = arpguard::recentAlerts(a, 8);
        if (n == 0) {
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("No spoofing seen", x, y);
            return;
        }

        const int16_t bottom = static_cast<int16_t>(list_.footer().y - 4);
        for (int i = 0; i < n; ++i) {
            if (y + 34 > bottom) break;
            char ip[20], mac[20];
            snprintf(ip, sizeof(ip), "%u.%u.%u.%u", a[i].ip[0], a[i].ip[1], a[i].ip[2], a[i].ip[3]);
            snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", a[i].mac[0], a[i].mac[1],
                     a[i].mac[2], a[i].mac[3], a[i].mac[4], a[i].mac[5]);
            // The IP, then its MAC and what it did on the line below: side by side, a long IP ran into
            // the MAC.
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kError);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(ip, x, y);
            y += 15;
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString(mac, x, y);
            g.setTextColor(theme::kWarning);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(a[i].kind == 1 ? "MAC changed" : "many IPs", static_cast<int16_t>(area.w - x), y);
            y += 19;
        }
    }

    void drawFooter(Gfx& g) {
        draw::button(g, list_.button(0, 2), arpguard::running() ? "Stop" : "Start");
        draw::button(g, list_.button(1, 2), "Clear");
    }

    ListLayout list_;
    char message_[80] = "";
    bool wasRunning_ = false;
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::ArpGuardScreen;
MANTIS_SCREEN(ArpGuardScreen)

#endif  // MANTIS_HAS_DISPLAY
