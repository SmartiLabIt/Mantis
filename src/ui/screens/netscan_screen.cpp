// Mantis - screen "Network": link info and a port scan of a host on a network you join.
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
#include "tools/netscan/netscan.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 5000;

// The background job: join the saved network if needed and scan the gateway. It runs on the worker
// task (worker::start), so the UI loop keeps polling the touch screen while it blocks.
char g_jobStatus[48] = "";
void netscanJob() { netscan::scanSaved(g_jobStatus, sizeof(g_jobStatus)); }

class NetscanScreen : public Screen {
public:
    const char* title() const override { return "Network"; }
    const char* subtitle() const override { return "Link info and a port scan"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "lan"; }
    uint16_t order() const override { return 175; }

    void leave() override { netscan::leave(); }

    bool update() override {
        if (scanning_) {
            if (worker::consumeDone()) {  // the background scan finished
                scanning_ = false;
                snprintf(message_, sizeof(message_), "%s", g_jobStatus);
                messageAt_ = millis();
            }
            return true;  // keep the spinner animating, and redraw on completion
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
        if (netscan::joined()) drawJoined(g, area);
        else drawIdle(g, area);
        drawFooter(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        const int nb = buttons();
        if (list_.button(0, nb).contains(x, y)) {  // Scan / Rescan
            startScan();
            return true;
        }
        if (nb == 3 && list_.button(2, nb).contains(x, y)) {  // More: after the last page, the first
            portsPage_ = (portsPage_ + 1) % portsPages_;
            return true;
        }
        if (nb >= 2 && list_.button(1, nb).contains(x, y)) {  // Leave
            netscan::leave();
            netscan::clearPorts();
            snprintf(message_, sizeof(message_), "Left the network");
            messageAt_ = millis();
            return true;
        }
        return false;
    }

private:
    // Scan; on a network Rescan and Leave, and More when the open ports take more than a page.
    int buttons() const { return !netscan::joined() ? 1 : portsPages_ > 1 ? 3 : 2; }

    void startScan() {
        if (!netscan::hasCreds()) {
            snprintf(message_, sizeof(message_), "Set the network: System > Updates");
            messageAt_ = millis();
            return;
        }
        if (worker::start(&netscanJob)) {  // runs on the background task
            scanning_ = true;
            portsPage_ = 0;
        }
    }

    void drawBusy(Gfx& g, const Rect& area) {
        draw::spinner(g, area.x + area.w / 2, area.y + area.h / 2 - 24, 14, theme::kAccent);
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(netscan::joined() ? "Scanning the host..." : "Joining and scanning...",
                     area.x + area.w / 2, area.y + area.h / 2 + 18);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("working - just a few seconds", area.x + area.w / 2, area.y + area.h / 2 + 40);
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
        char text[64];
        if (netscan::joined()) {
            snprintf(text, sizeof(text), "On %s", netscan::savedSsid());
            g.setTextColor(theme::kText);
        } else {
            snprintf(text, sizeof(text), "%s", netscan::hasCreds() ? netscan::savedSsid() : "No network set");
            g.setTextColor(theme::kTextDim);
        }
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
    }

    void drawIdle(Gfx& g, const Rect& area) {
        const int16_t top = static_cast<int16_t>(list_.header().y + list_.header().h + 8);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        const char* msg =
            netscan::hasCreds()
                ? "Tap Scan to join your network and look at it: the address it gives, the gateway, "
                  "and the open ports on the gateway."
                : "Set a network over USB first: netscan net <ssid> <pass>. Only your own networks "
                  "or ones you are authorized to test.";
        draw::wrapped(g, msg, area.x + 12, top, static_cast<int16_t>(area.w - 24), 18);
    }

    void drawJoined(Gfx& g, const Rect& area) {
        const netscan::Link& l = netscan::link();
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(list_.header().y + list_.header().h + 4);
        char v[24];

        constexpr int16_t kStep = 20;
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
        y += kStep + 2;

        g.drawFastHLine(x, y, static_cast<int16_t>(area.w - 2 * x), theme::kSeparator);
        y += 6;

        const uint8_t* t = netscan::lastTarget();
        const int n = netscan::openCount();
        portsPages_ = 1;
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (t[0] == 0 && t[1] == 0 && t[2] == 0 && t[3] == 0) {
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "Tap Rescan to port-scan the gateway for common services.", x, y,
                          static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }
        // The open ports, a page of whole rows at a time, in the room between this line and the buttons.
        constexpr int16_t kHeadH = 20;
        constexpr int16_t kRowH = 19;
        const int fit = (list_.footer().y - 4 - (y + kHeadH)) / kRowH;
        const int rows = fit > 0 ? fit : 1;
        if (n > rows) portsPages_ = (n + rows - 1) / rows;
        if (portsPage_ >= portsPages_) portsPage_ = 0;

        int16_t headW = static_cast<int16_t>(area.w - 2 * x);
        if (portsPages_ > 1) {
            char page[24];
            snprintf(page, sizeof(page), "%d/%d", portsPage_ + 1, portsPages_);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(page, static_cast<int16_t>(area.w - x), y);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            headW = static_cast<int16_t>(headW - g.textWidth(page) - 8);
        }
        char head[48];
        snprintf(head, sizeof(head), "%u.%u.%u.%u: %d open%s", t[0], t[1], t[2], t[3], n,
                 portsPages_ > 1 ? "" : n == 1 ? " port" : " ports");
        g.setTextColor(n > 0 ? theme::kText : theme::kTextDim);
        draw::fitted(g, head, x, y, headW);
        y += kHeadH;

        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "No common service ports answered. The host may still be up with other "
                             "ports, or filtered.",
                          x, y, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }

        const int first = portsPage_ * rows;
        for (int i = first; i < n && i < first + rows; ++i) {
            const uint16_t p = netscan::openAt(i);
            char num[8];
            snprintf(num, sizeof(num), "%u", p);
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(num, x, y);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kText);
            draw::fitted(g, ports::name(p), x + 60, y, static_cast<int16_t>(area.w - 2 * x - 60));
            y += kRowH;
        }
    }

    void drawFooter(Gfx& g) {
        const int nb = buttons();
        if (nb == 1) {
            draw::button(g, list_.button(0, 1), "Scan", netscan::hasCreds());
            return;
        }
        draw::button(g, list_.button(0, nb), "Rescan");
        draw::button(g, list_.button(1, nb), "Leave");
        if (nb == 3) draw::button(g, list_.button(2, nb), "More");
    }

    ListLayout list_;
    bool scanning_ = false;
    int portsPage_ = 0;   // the page of the open ports shown
    int portsPages_ = 1;  // how many there are, as last drawn
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::NetscanScreen;
MANTIS_SCREEN(NetscanScreen)

#endif  // MANTIS_HAS_DISPLAY
