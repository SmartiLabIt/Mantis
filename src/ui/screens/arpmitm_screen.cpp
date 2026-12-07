// Mantis - screen "ARP MITM": man-in-the-middle one host on the wired network.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/worker.h"
#include "hal/hal.h"
#include "tools/arpmitm/arpmitm.h"
#include "tools/ethernet/ethernet.h"
#include "tools/ethhosts/ethhosts.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 5000;

uint8_t g_jobVictim[4] = {};
char g_jobStatus[48] = "";
bool g_jobStop = false;
void mitmJob() {
    if (g_jobStop) {
        arpmitm::stop(g_jobStatus, sizeof(g_jobStatus));
    } else {
        arpmitm::start(g_jobVictim, g_jobStatus, sizeof(g_jobStatus));
    }
}

class ArpMitmScreen : public Screen {
public:
    const char* title() const override { return "ARP MITM"; }
    const char* subtitle() const override { return "Intercept one host"; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }
    const char* group() const override { return "Ethernet"; }
    const char* section() const override { return "Attack"; }
    const char* icon() const override { return "lan"; }
    uint16_t order() const override { return 10; }

    bool update() override {
        if (busy_) {
            if (worker::consumeDone()) {
                busy_ = false;
                snprintf(message_, sizeof(message_), "%s", g_jobStatus);
                messageAt_ = millis();
            }
            return true;
        }
        if (arpmitm::running()) return true;  // keep the counters ticking
        return false;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (busy_) {
            drawBusy(g, area);
            return;
        }
        drawHeader(g);
        if (arpmitm::running()) drawRunning(g, area);
        else drawPick(g, area);
        drawFooter(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        const int nb = 1;
        if (list_.button(0, nb).contains(x, y)) {
            if (arpmitm::running()) {
                g_jobStop = true;
                if (worker::start(&mitmJob)) busy_ = true;
            } else if (sel_ >= 0 && sel_ < ethhosts::count() && ethernet::started()) {
                memcpy(g_jobVictim, ethhosts::at(sel_).ip, 4);
                g_jobStop = false;
                if (worker::start(&mitmJob)) busy_ = true;
            }
            return true;
        }
        if (!arpmitm::running()) {  // pick a host from the list
            const int hit = list_.hit(x, y, ethhosts::count());
            if (hit >= 0) {
                sel_ = hit;
                return true;
            }
        }
        return false;
    }

private:
    void drawBusy(Gfx& g, const Rect& area) {
        draw::spinner(g, area.x + area.w / 2, area.y + area.h / 2 - 20, 14, theme::kAccent);
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(g_jobStop ? "Healing the caches..." : "Setting up...", area.x + area.w / 2,
                     area.y + area.h / 2 + 20);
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
        g.setTextColor(arpmitm::running() ? theme::kError : theme::kTextDim);
        draw::fitted(g, arpmitm::running() ? "MITM active" : "Pick a host to intercept", h.x + 8,
                     h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
    }

    void drawPick(Gfx& g, const Rect& area) {
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(list_.header().y + list_.header().h + 6);
        if (!ethernet::started() || !ethernet::link().hasIp) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "Bring the wired link up first (Ethernet tool). Only a network you own "
                             "or are authorized to test.",
                          x, y, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }
        const int n = ethhosts::count();
        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "No hosts yet. Run the Hosts scan first (Ethernet -> Hosts), then pick "
                             "one to place Mantis between it and the gateway.",
                          x, y, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }
        // The discovered hosts, selectable; the chosen one is highlighted.
        const int rows = list_.rows();
        for (int i = 0; i < rows && list_.first() + i < n; ++i) {
            const int idx = list_.first() + i;
            const Rect r = list_.row(i);
            const ethhosts::Host& host = ethhosts::at(idx);
            if (idx == sel_) {
                g.fillRoundRect(r.x, r.y, r.w, r.h, 5, theme::kPanelSel);
                g.fillRect(r.x, r.y + 4, 3, r.h - 8, theme::kError);
            }
            char ip[16], mac[20];
            snprintf(ip, sizeof(ip), "%u.%u.%u.%u", host.ip[0], host.ip[1], host.ip[2], host.ip[3]);
            snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", host.mac[0], host.mac[1],
                     host.mac[2], host.mac[3], host.mac[4], host.mac[5]);
            g.setFont(theme::kFontBold);
            g.setTextColor(idx == sel_ ? theme::kText : theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            g.drawString(ip, r.x + 8, r.y + r.h / 2);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.drawString(mac, r.x + r.w - 6, r.y + r.h / 2);
        }
        list_.drawFrame(g, n);
    }

    void drawRunning(Gfx& g, const Rect& area) {
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(list_.header().y + list_.header().h + 6);
        char v[40];
        const uint8_t* vi = arpmitm::victimIp();
        const uint8_t* vm = arpmitm::victimMac();
        const uint8_t* gi = arpmitm::gatewayIp();

        snprintf(v, sizeof(v), "%u.%u.%u.%u", vi[0], vi[1], vi[2], vi[3]);
        draw::keyValue(g, x, y, "Host", v);
        y += 20;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", vm[0], vm[1], vm[2], vm[3], vm[4], vm[5]);
        draw::keyValue(g, x, y, "Host MAC", v);
        y += 20;
        snprintf(v, sizeof(v), "%u.%u.%u.%u", gi[0], gi[1], gi[2], gi[3]);
        draw::keyValue(g, x, y, "Gateway", v);
        y += 20 + 2;
        g.drawFastHLine(x, y, static_cast<int16_t>(area.w - 2 * x), theme::kSeparator);
        y += 8;

        const arpmitm::Stats& s = arpmitm::stats();
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        snprintf(v, sizeof(v), "%lu", (unsigned long)s.toGateway);
        g.drawString("host -> gateway", x, y);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(v, static_cast<int16_t>(area.w - x), y);
        y += 22;
        snprintf(v, sizeof(v), "%lu", (unsigned long)s.toHost);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("gateway -> host", x, y);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(v, static_cast<int16_t>(area.w - x), y);
        y += 26;
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, "Relaying both ways - the host keeps working. Stop heals the caches.", x, y,
                      static_cast<int16_t>(area.w - 2 * x), 16);
    }

    void drawFooter(Gfx& g) {
        if (arpmitm::running()) {
            draw::button(g, list_.button(0, 1), "Stop");
        } else {
            const bool can = ethernet::started() && ethernet::link().hasIp && sel_ >= 0 &&
                             sel_ < ethhosts::count();
            draw::button(g, list_.button(0, 1), "Start", can);
        }
    }

    ListLayout list_;
    int sel_ = -1;
    bool busy_ = false;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::ArpMitmScreen;
MANTIS_SCREEN(ArpMitmScreen)

#endif  // MANTIS_HAS_DISPLAY
