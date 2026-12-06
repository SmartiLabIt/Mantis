// Mantis - screen "Network": link info and a port scan of a host on a network you join.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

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
        // Run the (blocking) join + scan only after "Working..." has been drawn.
        if (busy_ && busyDrawn_) {
            char status[48];
            netscan::scanSaved(status, sizeof(status));
            snprintf(message_, sizeof(message_), "%s", status);
            messageAt_ = millis();
            busy_ = false;
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (busy_) {
            drawBusy(g, area);
            busyDrawn_ = true;
            return;
        }
        drawHeader(g);
        if (netscan::joined()) drawJoined(g, area);
        else drawIdle(g, area);
        drawFooter(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        const int nb = netscan::joined() ? 2 : 1;
        if (list_.button(0, nb).contains(x, y)) {  // Scan / Rescan
            startScan();
            return true;
        }
        if (nb == 2 && list_.button(1, nb).contains(x, y)) {  // Leave
            netscan::leave();
            netscan::clearPorts();
            snprintf(message_, sizeof(message_), "Left the network");
            messageAt_ = millis();
            return true;
        }
        return false;
    }

private:
    void startScan() {
        if (!netscan::hasCreds()) {
            snprintf(message_, sizeof(message_), "Set network: console 'netscan net'");
            messageAt_ = millis();
            return;
        }
        busy_ = true;  // the work runs from update(), after "Working..." is drawn
        busyDrawn_ = false;
    }

    void drawBusy(Gfx& g, const Rect& area) {
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(netscan::joined() ? "Scanning the host..." : "Joining and scanning...",
                     area.x + area.w / 2, area.y + area.h / 2 - 10);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("the screen pauses a few seconds", area.x + area.w / 2, area.y + area.h / 2 + 14);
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
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (t[0] == 0 && t[1] == 0 && t[2] == 0 && t[3] == 0) {
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "Tap Rescan to port-scan the gateway for common services.", x, y,
                          static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }
        char head[48];
        snprintf(head, sizeof(head), "%u.%u.%u.%u: %d open port%s", t[0], t[1], t[2], t[3], n,
                 n == 1 ? "" : "s");
        g.setTextColor(n > 0 ? theme::kText : theme::kTextDim);
        draw::fitted(g, head, x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 20;

        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "No common service ports answered. The host may still be up with other "
                             "ports, or filtered.",
                          x, y, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }

        // The open ports fit in the room below; if there are more than fit, say so.
        const int16_t bottom = static_cast<int16_t>(list_.footer().y - 4);
        const int rowH = 19;
        int shown = 0;
        for (int i = 0; i < n; ++i) {
            if (y + rowH > bottom) {
                char more[24];
                snprintf(more, sizeof(more), "... %d more (console)", n - shown);
                g.setTextColor(theme::kTextDim);
                draw::fitted(g, more, x, y, static_cast<int16_t>(area.w - 2 * x));
                break;
            }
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
            y += rowH;
            ++shown;
        }
    }

    void drawFooter(Gfx& g) {
        if (netscan::joined()) {
            draw::button(g, list_.button(0, 2), "Rescan");
            draw::button(g, list_.button(1, 2), "Leave");
        } else {
            draw::button(g, list_.button(0, 1), "Scan", netscan::hasCreds());
        }
    }

    ListLayout list_;
    bool busy_ = false;
    bool busyDrawn_ = false;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::NetscanScreen;
MANTIS_SCREEN(NetscanScreen)

#endif  // MANTIS_HAS_DISPLAY
