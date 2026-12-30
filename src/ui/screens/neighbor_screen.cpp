// Mantis - screen "Neighbor": which switch and port you are on, from LLDP/CDP.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/ethernet/ethernet.h"
#include "tools/neighbor/neighbor.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 4000;

class NeighborScreen : public Screen {
public:
    const char* title() const override { return "Neighbor"; }
    const char* subtitle() const override { return "Switch and port (LLDP/CDP)"; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }
    const char* group() const override { return "Ethernet"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "lan"; }
    uint16_t order() const override { return 25; }

    bool update() override {  // while it runs, and once more when it stops (a failure shows)
        const bool r = neighbor::running();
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
        if (list_.button(0, 1).contains(x, y)) {
            if (neighbor::running()) {
                neighbor::stop();
                note("Stopped");
            } else {
                char status[48] = "";
                neighbor::start(status, sizeof(status));
                note(status[0] ? status : "Listening");
            }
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
        const char* t = neighbor::has() ? "Neighbour found" : (neighbor::running() ? "Listening..." : (neighbor::problem()[0] ? neighbor::problem() : "Stopped"));
        g.setTextColor(neighbor::has() ? theme::kText : theme::kTextDim);
        draw::fitted(g, t, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
    }

    void drawBody(Gfx& g, const Rect& area) {
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(list_.header().y + list_.header().h + 8);

        if (!neighbor::has()) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const char* msg = neighbor::running()
                ? "Listening for the switch you are plugged into. A managed switch (or AP, phone, NAS) "
                  "sends LLDP or CDP about every 30 seconds - give it a moment."
                : "Tap Start to find which switch and port you are on, from the LLDP/CDP it sends. "
                  "Unmanaged switches stay silent.";
            draw::wrapped(g, msg, x, y, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }

        const lldp::Neighbour& n = neighbor::get();
        char v[48];
        if (n.name[0]) {
            draw::keyValue(g, x, y, "Switch", n.name);
            y += 20;
        }
        if (n.port[0]) {
            draw::keyValue(g, x, y, "Port", n.port);
            y += 20;
        }
        if (n.vlan) {
            snprintf(v, sizeof(v), "%u", n.vlan);
            draw::keyValue(g, x, y, "VLAN", v);
            y += 20;
        }
        if (n.mgmtIp[0] | n.mgmtIp[1] | n.mgmtIp[2] | n.mgmtIp[3]) {
            snprintf(v, sizeof(v), "%u.%u.%u.%u", n.mgmtIp[0], n.mgmtIp[1], n.mgmtIp[2], n.mgmtIp[3]);
            draw::keyValue(g, x, y, "Mgmt IP", v);
            y += 20;
        }
        if (n.chassis[0]) {
            draw::keyValue(g, x, y, "Chassis", n.chassis);
            y += 20;
        }
        y += 4;
        if (n.platform[0]) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, n.platform, x, y, static_cast<int16_t>(area.w - 2 * x), 16);
            y += 34;
        }
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(n.protocol, x, static_cast<int16_t>(list_.footer().y - 18));
    }

    void drawFooter(Gfx& g) {
        draw::button(g, list_.button(0, 1), neighbor::running() ? "Stop" : "Start");
    }

    ListLayout list_;
    char message_[80] = "";
    bool wasRunning_ = false;
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::NeighborScreen;
MANTIS_SCREEN(NeighborScreen)

#endif  // MANTIS_HAS_DISPLAY
