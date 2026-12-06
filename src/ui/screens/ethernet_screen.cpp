// Mantis - screen "Ethernet": the wired link and its IP info, through a W5500.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/worker.h"
#include "hal/hal.h"
#include "tools/ethernet/ethernet.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 5000;

// The background job: bring the wired link up and wait for DHCP. Runs on the worker task so the UI
// loop keeps polling the touch screen while it blocks.
char g_jobStatus[48] = "";
void ethernetJob() { ethernet::up(g_jobStatus, sizeof(g_jobStatus)); }

class EthernetScreen : public Screen {
public:
    const char* title() const override { return "Ethernet"; }
    const char* subtitle() const override { return "Wired link and IP info"; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }
    const char* group() const override { return "Ethernet"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "ethernet"; }
    uint16_t order() const override { return 10; }

    bool update() override {
        if (connecting_) {
            if (worker::consumeDone()) {  // the background bring-up finished
                connecting_ = false;
                snprintf(message_, sizeof(message_), "%s", g_jobStatus);
                messageAt_ = millis();
            }
            return true;  // keep the spinner animating, and redraw on completion
        }
        // While up, refresh the link state once a second (cable in/out, DHCP arriving).
        if (ethernet::started()) {
            const uint32_t now = millis();
            if (now - lastRefresh_ >= 1000) {
                lastRefresh_ = now;
                ethernet::refresh();
                return true;
            }
        }
        return false;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (connecting_) {
            drawBusy(g, area);
            return;
        }
        drawHeader(g);
        if (ethernet::started()) drawUp(g, area);
        else drawIdle(g, area);
        drawFooter(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        const int nb = ethernet::started() ? 2 : 1;
        if (list_.button(0, nb).contains(x, y)) {  // Connect / Refresh
            if (ethernet::started()) {
                ethernet::refresh();
                snprintf(message_, sizeof(message_), "Refreshed");
                messageAt_ = millis();
            } else if (worker::start(&ethernetJob)) {
                connecting_ = true;  // bring-up runs on the background task
            }
            return true;
        }
        if (nb == 2 && list_.button(1, nb).contains(x, y)) {  // Down
            ethernet::down();
            snprintf(message_, sizeof(message_), "Interface down");
            messageAt_ = millis();
            return true;
        }
        return false;
    }

private:
    void drawBusy(Gfx& g, const Rect& area) {
        draw::spinner(g, area.x + area.w / 2, area.y + area.h / 2 - 24, 14, theme::kAccent);
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString("Bringing the link up...", area.x + area.w / 2, area.y + area.h / 2 + 18);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("working - just a few seconds", area.x + area.w / 2, area.y + area.h / 2 + 40);
    }

    void drawHeader(Gfx& g) {
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        const ethernet::Link& l = ethernet::link();
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setTextColor(theme::kAccent);
            draw::fitted(g, message_, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
            return;
        }
        const char* text = !l.started ? "Interface down" : l.linkUp ? "Link up" : "No link";
        g.setTextColor(l.started && l.linkUp ? theme::kText : theme::kTextDim);
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
    }

    void drawIdle(Gfx& g, const Rect& area) {
        const int16_t top = static_cast<int16_t>(list_.header().y + list_.header().h + 8);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g,
                      "Plug an Ethernet cable into the W5500, then tap Connect to bring the wired "
                      "link up and get an address by DHCP.",
                      area.x + 12, top, static_cast<int16_t>(area.w - 24), 18);
    }

    void drawUp(Gfx& g, const Rect& area) {
        const ethernet::Link& l = ethernet::link();
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(list_.header().y + list_.header().h + 4);
        char v[40];

        constexpr int16_t kStep = 20;
        if (l.linkUp) {
            snprintf(v, sizeof(v), "%u Mbps %s", l.speedMbps, l.fullDuplex ? "full" : "half");
            draw::keyValue(g, x, y, "Link", v);
        } else {
            draw::keyValue(g, x, y, "Link", "no cable");
        }
        y += kStep;
        draw::keyValue(g, x, y, "MAC", l.mac[0] ? l.mac : "--");
        y += kStep + 2;

        g.drawFastHLine(x, y, static_cast<int16_t>(area.w - 2 * x), theme::kSeparator);
        y += 6;

        if (!l.linkUp) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "No link. Check the cable and the switch, then tap Refresh.", x, y,
                          static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }
        if (!l.hasIp) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "Link up, waiting for a DHCP address...", x, y,
                          static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }

        snprintf(v, sizeof(v), "%u.%u.%u.%u", l.ip[0], l.ip[1], l.ip[2], l.ip[3]);
        draw::keyValue(g, x, y, "Address", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u.%u.%u.%u", l.gw[0], l.gw[1], l.gw[2], l.gw[3]);
        draw::keyValue(g, x, y, "Gateway", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u.%u.%u.%u", l.mask[0], l.mask[1], l.mask[2], l.mask[3]);
        draw::keyValue(g, x, y, "Subnet", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u.%u.%u.%u", l.dns[0], l.dns[1], l.dns[2], l.dns[3]);
        draw::keyValue(g, x, y, "DNS", v);
    }

    void drawFooter(Gfx& g) {
        if (ethernet::started()) {
            draw::button(g, list_.button(0, 2), "Refresh");
            draw::button(g, list_.button(1, 2), "Down");
        } else {
            draw::button(g, list_.button(0, 1), "Connect");
        }
    }

    ListLayout list_;
    bool connecting_ = false;
    uint32_t lastRefresh_ = 0;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::EthernetScreen;
MANTIS_SCREEN(EthernetScreen)

#endif  // MANTIS_HAS_DISPLAY
