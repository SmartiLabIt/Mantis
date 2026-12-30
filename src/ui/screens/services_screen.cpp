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
#include "tools/link/link.h"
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
    if (!c5::available() && !ethernet::started()) ethernet::up(tmp, sizeof(tmp));  // the C5 brings its own up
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

    void enter() override { list_.reset(); }

    bool update() override {
        if (scanning_) {
            if (worker::consumeDone()) {
                scanning_ = false;
                snprintf(message_, sizeof(message_), "%s", g_jobStatus);
                messageAt_ = millis();
                list_.reset();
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
        drawList(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        const int n = services::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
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

    void drawList(Gfx& g) {
        const int n = services::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setTextColor(theme::kAccent);
            draw::fitted(g, message_, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
        } else {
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

        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g,
                          "Tap Scan to find the devices on the wired network by what they announce: "
                          "mDNS (web, printers, AirPlay, Chromecast), SSDP/UPnP (TVs, routers) and "
                          "NetBIOS (Windows names).",
                          r.x + 8, static_cast<int16_t>(r.y + 6), static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), services::at(list_.first() + v));
        }
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), n > 0 ? "Rescan" : "Scan");
    }

    void drawRow(Gfx& g, const Rect& r, const services::Service& s) {
        char ipp[22];
        snprintf(ipp, sizeof(ipp), "%u.%u.%u.%u", s.ip[0], s.ip[1], s.ip[2], s.ip[3]);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(s.kind, r.x + 8, static_cast<int16_t>(r.y + 4));
        // IP on the right of the top line.
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(ipp, static_cast<int16_t>(r.x + r.w - 4), static_cast<int16_t>(r.y + 5));
        // Name on the second line.
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, s.name, r.x + 8, static_cast<int16_t>(r.y + 20), static_cast<int16_t>(r.w - 16));
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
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
