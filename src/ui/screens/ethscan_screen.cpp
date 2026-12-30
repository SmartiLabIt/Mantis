// Mantis - screen "Port scan": a port scan of a host you pick on the wired W5500 link.
//
// Two views: a list of the hosts on the wire (from an ARP sweep) that you tap to choose, then the open
// ports of the chosen host. Both paginate, so every host and every open port is reachable on the
// device, not only in the console.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/worker.h"
#include "hal/hal.h"
#include "mantis_ports.h"
#include "tools/ethernet/ethernet.h"
#include "tools/link/link.h"
#include "tools/ethhosts/ethhosts.h"
#include "tools/ethscan/ethscan.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 5000;

// Background jobs on the worker task, so the UI loop keeps polling the touch screen while they block.
char g_status[48] = "";
uint8_t g_target[4] = {0, 0, 0, 0};

void findHostsJob() {
    char tmp[48];
    if (!c5::available() && !ethernet::started()) ethernet::up(tmp, sizeof(tmp));  // the C5 brings its own up
    ethhosts::scan(g_status, sizeof(g_status));
}

void portScanJob() {
    char tmp[48];
    if (!c5::available() && !ethernet::started()) ethernet::up(tmp, sizeof(tmp));  // the C5 brings its own up
    ethscan::scanHost(g_target, g_status, sizeof(g_status));
}

class EthscanScreen : public Screen {
public:
    const char* title() const override { return "Port scan"; }
    const char* subtitle() const override { return "Pick a host, scan its ports"; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }
    const char* group() const override { return "Ethernet"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "lan"; }
    uint16_t order() const override { return 20; }

    void enter() override {
        hostMode_ = true;
        list_.reset();
    }

    bool update() override {
        if (sweeping_ || scanning_) {
            if (worker::consumeDone()) {
                snprintf(message_, sizeof(message_), "%s", g_status);
                messageAt_ = millis();
                if (scanning_) hostMode_ = false;  // show the ports of the host we just scanned
                sweeping_ = false;
                scanning_ = false;
                list_.reset();
            }
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (sweeping_) {
            drawBusy(g, area, ethernet::started() ? "Sweeping the subnet..." : "Link up and sweeping...",
                     "ARP sweep - a few seconds");
            return;
        }
        if (scanning_) {
            drawBusy(g, area, "Scanning the host...", "common service ports");
            return;
        }
        if (hostMode_) drawHostList(g);
        else drawResults(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (hostMode_) {
            const int n = ethhosts::count();
            if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
            if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
            if (list_.button(2, 3).contains(x, y)) {  // Find hosts (ARP sweep)
                if (worker::start(&findHostsJob)) sweeping_ = true;
                return true;
            }
            const int i = list_.hit(x, y, n);  // tap a host to port-scan it
            if (i >= 0) {
                memcpy(g_target, ethhosts::at(i).ip, 4);
                if (worker::start(&portScanJob)) scanning_ = true;
                return true;
            }
            return false;
        }
        // Results view.
        const int n = ethscan::openCount();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {  // Back to the host list
            hostMode_ = true;
            list_.reset();
            return true;
        }
        return false;
    }

private:
    void drawBusy(Gfx& g, const Rect& area, const char* line, const char* sub) {
        draw::spinner(g, area.x + area.w / 2, area.y + area.h / 2 - 24, 14, theme::kAccent);
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(line, area.x + area.w / 2, area.y + area.h / 2 + 18);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString(sub, area.x + area.w / 2, area.y + area.h / 2 + 40);
    }

    void drawHeaderLine(Gfx& g, const char* text, bool strong) {
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setTextColor(theme::kAccent);
            draw::fitted(g, message_, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
            return;
        }
        g.setTextColor(strong ? theme::kText : theme::kTextDim);
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
    }

    void drawHostList(Gfx& g) {
        const int n = ethhosts::count();
        list_.clamp(n);
        char head[32];
        if (n > 0) snprintf(head, sizeof(head), "%d host%s - tap to scan", n, n == 1 ? "" : "s");
        else snprintf(head, sizeof(head), "%s", ethernet::started() ? "On the wire" : "Wired link down");
        drawHeaderLine(g, head, n > 0);

        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g,
                          "Tap 'Find' to list the hosts on the wire (an ARP sweep), then tap one to "
                          "port-scan it. Only a network you may test.",
                          r.x + 8, static_cast<int16_t>(r.y + 6), static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            const ethhosts::Host& host = ethhosts::at(list_.first() + v);
            const Rect r = list_.row(v);
            char ip[16], mac[20];
            snprintf(ip, sizeof(ip), "%u.%u.%u.%u", host.ip[0], host.ip[1], host.ip[2], host.ip[3]);
            snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", host.mac[0], host.mac[1],
                     host.mac[2], host.mac[3], host.mac[4], host.mac[5]);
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
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), n > 0 ? "Rescan" : "Find");
    }

    void drawResults(Gfx& g) {
        const int n = ethscan::openCount();
        list_.clamp(n);
        const uint8_t* t = ethscan::lastTarget();
        char head[48];
        snprintf(head, sizeof(head), "%u.%u.%u.%u: %d open port%s", t[0], t[1], t[2], t[3], n,
                 n == 1 ? "" : "s");
        drawHeaderLine(g, head, n > 0);

        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g,
                          "No common service ports answered. The host may be up with other ports, or "
                          "filtered. Tap Back to pick another host.",
                          r.x + 8, static_cast<int16_t>(r.y + 6), static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            const uint16_t p = ethscan::openAt(list_.first() + v);
            const Rect r = list_.row(v);
            char num[8];
            snprintf(num, sizeof(num), "%u", p);
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            g.drawString(num, r.x + 8, r.y + r.h / 2);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            draw::fitted(g, ports::name(p), static_cast<int16_t>(r.x + 66), r.y + r.h / 2,
                         static_cast<int16_t>(r.w - 74));
            g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
        }
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), "Back");
    }

    ListLayout list_;
    bool hostMode_ = true;
    bool sweeping_ = false;
    bool scanning_ = false;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::EthscanScreen;
MANTIS_SCREEN(EthscanScreen)

#endif  // MANTIS_HAS_DISPLAY
