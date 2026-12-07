// Mantis - screen "Services": the devices on the wired network, by mDNS service.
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
#include "tools/services/services.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 5000;

char g_jobStatus[48] = "";
void servicesJob() {
    char tmp[48];
    if (!ethernet::started()) ethernet::up(tmp, sizeof(tmp));
    services::scan(g_jobStatus, sizeof(g_jobStatus));
}

class ServicesScreen : public Screen {
public:
    const char* title() const override { return "Services"; }
    const char* subtitle() const override { return "Devices by mDNS service"; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }
    const char* group() const override { return "Ethernet"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "lan"; }
    uint16_t order() const override { return 30; }

    bool update() override {
        if (scanning_) {
            if (worker::consumeDone()) {
                scanning_ = false;
                snprintf(message_, sizeof(message_), "%s", g_jobStatus);
                messageAt_ = millis();
            }
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (scanning_) {
            drawBusy(g, area);
            return;
        }
        drawHeader(g);
        drawBody(g, area);
        drawFooter(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (list_.button(0, 1).contains(x, y)) {
            if (worker::start(&servicesJob)) scanning_ = true;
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
        g.drawString("Scanning the LAN...", area.x + area.w / 2, area.y + area.h / 2 + 18);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("mDNS, SSDP, NetBIOS", area.x + area.w / 2, area.y + area.h / 2 + 40);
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
        const int n = services::count();
        char text[32];
        if (n > 0) {
            snprintf(text, sizeof(text), "%d service%s", n, n == 1 ? "" : "s");
            g.setTextColor(theme::kText);
        } else {
            snprintf(text, sizeof(text), "%s", ethernet::started() ? "On the wire" : "Wired link down");
            g.setTextColor(theme::kTextDim);
        }
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
    }

    void drawBody(Gfx& g, const Rect& area) {
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(list_.header().y + list_.header().h + 6);
        const int n = services::count();

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g,
                          "Tap Scan to find the devices on the wired network by what they announce: "
                          "mDNS (web, printers, AirPlay, Chromecast), SSDP/UPnP (TVs, routers) and "
                          "NetBIOS (Windows names). Unmount the SD card first.",
                          x, y, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }

        const int16_t bottom = static_cast<int16_t>(list_.footer().y - 4);
        const int rowH = 22;
        int shown = 0;
        for (int i = 0; i < n; ++i) {
            if (y + rowH > bottom) {
                char more[28];
                snprintf(more, sizeof(more), "... %d more (console)", n - shown);
                g.setFont(theme::kFontSmall);
                g.setTextColor(theme::kTextDim);
                g.setTextDatum(lgfx::textdatum_t::top_left);
                draw::fitted(g, more, x, y, static_cast<int16_t>(area.w - 2 * x));
                break;
            }
            const services::Service& s = services::at(i);
            char ipp[22];
            snprintf(ipp, sizeof(ipp), "%u.%u.%u.%u", s.ip[0], s.ip[1], s.ip[2], s.ip[3]);
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(s.kind, x, y);
            const int16_t nameX = static_cast<int16_t>(x + g.textWidth(s.kind) + 8);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(ipp, static_cast<int16_t>(area.w - x), y + 1);
            const int16_t ipLeft = static_cast<int16_t>(area.w - x - g.textWidth(ipp) - 8);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::fitted(g, s.name, nameX, y + 1, static_cast<int16_t>(ipLeft - nameX));
            y += rowH;
            ++shown;
        }
    }

    void drawFooter(Gfx& g) {
        draw::button(g, list_.button(0, 1), services::count() > 0 ? "Rescan" : "Scan");
    }

    ListLayout list_;
    bool scanning_ = false;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::ServicesScreen;
MANTIS_SCREEN(ServicesScreen)

#endif  // MANTIS_HAS_DISPLAY
