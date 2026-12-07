// Mantis - screen "Port scan": a port scan of a host over the wired W5500 link.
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
#include "tools/ethscan/ethscan.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 5000;

// The background job: bring the wired link up if needed and scan the gateway. Runs on the worker
// task (worker::start), so the UI loop keeps polling the touch screen while it blocks.
char g_jobStatus[48] = "";
void ethscanJob() { ethscan::scan(g_jobStatus, sizeof(g_jobStatus)); }

class EthscanScreen : public Screen {
public:
    const char* title() const override { return "Port scan"; }
    const char* subtitle() const override { return "Scan a host on the wire"; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }
    const char* group() const override { return "Ethernet"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "lan"; }
    uint16_t order() const override { return 20; }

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
        drawBody(g, area);
        drawFooter(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (list_.button(0, 1).contains(x, y)) {  // Scan / Rescan
            if (worker::start(&ethscanJob)) scanning_ = true;  // runs on the background task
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
        g.drawString(ethernet::started() ? "Scanning the host..." : "Link up and scanning...",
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
        const ethernet::Link& l = ethernet::link();
        const bool up = l.started && l.hasIp;
        g.setTextColor(up ? theme::kText : theme::kTextDim);
        draw::fitted(g, up ? "On the wire" : "Wired link down", h.x + 8, h.y + h.h / 2,
                     static_cast<int16_t>(h.w - 16));
    }

    void drawBody(Gfx& g, const Rect& area) {
        const ethernet::Link& l = ethernet::link();
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(list_.header().y + list_.header().h + 8);

        if (!l.started || !l.hasIp) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g,
                          "Tap Scan to bring the wired link up and port-scan the gateway for common "
                          "services. Unmount the SD card first - it shares the bus. Only a network "
                          "you own or may test.",
                          x, y, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }

        char v[24];
        snprintf(v, sizeof(v), "%u.%u.%u.%u", l.gw[0], l.gw[1], l.gw[2], l.gw[3]);
        draw::keyValue(g, x, y, "Gateway", v);
        y += 22;
        g.drawFastHLine(x, y, static_cast<int16_t>(area.w - 2 * x), theme::kSeparator);
        y += 6;

        const uint8_t* t = ethscan::lastTarget();
        const int n = ethscan::openCount();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (t[0] == 0 && t[1] == 0 && t[2] == 0 && t[3] == 0) {
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "Tap Scan to port-scan the gateway for common services.", x, y,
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
            const uint16_t p = ethscan::openAt(i);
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
        const bool up = ethernet::started() && ethernet::link().hasIp;
        draw::button(g, list_.button(0, 1), up && ethscan::lastTarget()[0] ? "Rescan" : "Scan");
    }

    ListLayout list_;
    bool scanning_ = false;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::EthscanScreen;
MANTIS_SCREEN(EthscanScreen)

#endif  // MANTIS_HAS_DISPLAY
