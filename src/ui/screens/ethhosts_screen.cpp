// Mantis - screen "Hosts": the hosts on the wired network, from an ARP sweep.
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
#include "tools/ethhosts/ethhosts.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 5000;

// The background job: bring the link up if needed and sweep the subnet. Runs on the worker task.
char g_jobStatus[48] = "";
void ethhostsJob() {
    char tmp[48];
    if (!c5::available() && !ethernet::started()) ethernet::up(tmp, sizeof(tmp));  // the C5 brings its own up
    ethhosts::scan(g_jobStatus, sizeof(g_jobStatus));
}

class EthhostsScreen : public Screen {
public:
    const char* title() const override { return "Hosts"; }
    const char* subtitle() const override { return "Hosts on the wired network"; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }
    const char* group() const override { return "Ethernet"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "lan"; }
    uint16_t order() const override { return 15; }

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
        const int n = ethhosts::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
            if (worker::start(&ethhostsJob)) scanning_ = true;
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
        g.drawString(ethernet::started() ? "Sweeping the subnet..." : "Link up and sweeping...",
                     area.x + area.w / 2, area.y + area.h / 2 + 18);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("ARP sweep - a few seconds", area.x + area.w / 2, area.y + area.h / 2 + 40);
    }

    void drawList(Gfx& g) {
        const int n = ethhosts::count();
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
                snprintf(text, sizeof(text), "%d host%s on the wire", n, n == 1 ? "" : "s");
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
                          "Tap Scan to find the hosts on the wired network (an ARP sweep); the wired link "
                          "comes up by itself. Only a network you own or may test.",
                          r.x + 8, static_cast<int16_t>(r.y + 6), static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), ethhosts::at(list_.first() + v));
        }
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), n > 0 ? "Rescan" : "Scan");
    }

    void drawRow(Gfx& g, const Rect& r, const ethhosts::Host& host) {
        char ip[16], mac[20];
        snprintf(ip, sizeof(ip), "%u.%u.%u.%u", host.ip[0], host.ip[1], host.ip[2], host.ip[3]);
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", host.mac[0], host.mac[1], host.mac[2],
                 host.mac[3], host.mac[4], host.mac[5]);
        // The IP above, the MAC below it: side by side, a long IP ran into the MAC.
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.drawString(ip, r.x + 8, static_cast<int16_t>(r.y + 11));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString(mac, r.x + 8, static_cast<int16_t>(r.y + 26));
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    ListLayout list_;
    bool scanning_ = false;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::EthhostsScreen;
MANTIS_SCREEN(EthhostsScreen)

#endif  // MANTIS_HAS_DISPLAY
