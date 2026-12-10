// Mantis - screen "LoopMax": SmartiLab LoopMaxPro devices, by AP scan and by mDNS on the network.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/worker.h"
#include "hal/hal.h"
#include "tools/link/link.h"
#include "tools/loopmax/loopmax.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 4000;

// The background job: join the saved network and search it with mDNS. Runs on the worker task so
// the UI loop keeps polling the touch screen while it blocks.
char g_jobStatus[48] = "";
void loopmaxJob() { loopmax::browseSaved(g_jobStatus, sizeof(g_jobStatus)); }

class LoopmaxScreen : public Screen {
public:
    const char* title() const override { return "LoopMax"; }
    const char* subtitle() const override { return "SmartiLab devices nearby"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "device"; }
    uint16_t order() const override { return 170; }

    void enter() override {
        detail_ = false;
        list_.reset();
        if (c5::available()) c5::requestWifi();  // the AP scan is a view over wifiscan - fill it from the C5
        else loopmax::startAp();
        loopmax::refreshAp();
    }
    void leave() override { loopmax::stopAp(); }

    bool update() override {
        if (searching_) {
            if (worker::consumeDone()) {  // the background LAN search finished
                searching_ = false;
                snprintf(message_, sizeof(message_), "%s", g_jobStatus);
                messageAt_ = millis();
            }
            return true;  // keep the spinner animating, and redraw on completion
        }
        const uint32_t now = millis();
        if (now - lastDraw_ < (c5::scanning() ? 150u : 1000u)) return false;
        lastDraw_ = now;
        if (loopmax::apRunning() || c5::available()) loopmax::refreshAp();  // pick up the C5's networks too
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (searching_) {
            drawBusy(g, area);
            return;
        }
        if (detail_) drawDetail(g, area);
        else drawList(g);
    }

    void drawBusy(Gfx& g, const Rect& area) {
        draw::spinner(g, area.x + area.w / 2, area.y + area.h / 2 - 24, 14, theme::kAccent);
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString("Searching the network...", area.x + area.w / 2, area.y + area.h / 2 + 18);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("working - just a few seconds", area.x + area.w / 2, area.y + area.h / 2 + 40);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (detail_) {
            detail_ = false;
            return true;
        }
        const int n = loopmax::count();
        if (list_.button(0, 4).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 4).contains(x, y)) return list_.page(+1, n);
        if (c5::scanning()) return true;  // scan in flight: Scan/LAN and row-select are disabled
        if (list_.button(2, 4).contains(x, y)) {
            if (c5::available()) c5::requestWifi();  // re-scan on the C5
            else if (loopmax::apRunning()) loopmax::stopAp();
            else loopmax::startAp();
            return true;
        }
        if (list_.button(3, 4).contains(x, y)) {
            if (loopmax::hasCreds()) {
                if (worker::start(&loopmaxJob)) searching_ = true;  // runs on the background task
            } else {
                snprintf(message_, sizeof(message_), "Set network: console 'loopmax net'");
                messageAt_ = millis();
            }
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0 || i >= n) return false;
        selected_ = i;
        detail_ = true;
        return true;
    }

private:
    void drawList(Gfx& g) {
        const int n = loopmax::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setTextColor(theme::kAccent);
            draw::fitted(g, message_, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
        } else {
            char text[48];
            snprintf(text, sizeof(text), "%s  %d device%s", loopmax::apRunning() ? "Scanning..." : "Paused", n,
                     n == 1 ? "" : "s");
            g.setTextColor(n > 0 ? theme::kText : theme::kTextDim);
            draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
        }

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g,
                          "No LoopMaxPro devices yet. Devices in AP mode show here; tap LAN to search your network.",
                          r.x + 8, r.y + 8, static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), loopmax::device(list_.first() + v));
        }

        if (c5::scanning()) draw::busySpinner(g, list_.header());
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 4), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 4), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 4), loopmax::apRunning() ? "Stop" : "Scan", !c5::scanning());
        draw::button(g, list_.button(3, 4), "LAN", loopmax::hasCreds() && !c5::scanning());
    }

    void drawRow(Gfx& g, const Rect& r, const loopmax::Device& d) {
        const uint16_t col = d.lan ? theme::kAccent : theme::kCyan;
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(col);
        draw::fitted(g, d.name[0] ? d.name : d.key, r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 16));

        char text[72];
        if (d.lan) {
            snprintf(text, sizeof(text), "%s %s  %u.%u.%u.%u", d.product[0] ? d.product : "LoopMaxPro",
                     d.version, d.ip[0], d.ip[1], d.ip[2], d.ip[3]);
        } else {
            snprintf(text, sizeof(text), "AP mode  ch %u  %d dBm", d.channel, d.rssi);
        }
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, text, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 16));
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        if (selected_ < 0 || selected_ >= loopmax::count()) {
            detail_ = false;
            drawList(g);
            return;
        }
        const loopmax::Device& d = loopmax::device(selected_);
        const int16_t x = 12;
        int16_t y = area.y + 10;
        g.setFont(theme::kFontBold);
        g.setTextColor(d.lan ? theme::kAccent : theme::kCyan);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, d.name[0] ? d.name : d.key, x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 28;

        constexpr int16_t kStep = 21;
        char v[48];
        draw::keyValue(g, x, y, "Product", d.product[0] ? d.product : "LoopMaxPro");
        y += kStep;
        if (d.version[0]) {
            draw::keyValue(g, x, y, "Version", d.version);
            y += kStep;
        }
        draw::keyValue(g, x, y, "Seen as", d.lan && d.ap ? "LAN + AP" : d.lan ? "on the network" : "access point");
        y += kStep;
        if (d.lan) {
            snprintf(v, sizeof(v), "%u.%u.%u.%u", d.ip[0], d.ip[1], d.ip[2], d.ip[3]);
            draw::keyValue(g, x, y, "Address", v);
            y += kStep;
        }
        if (d.ap) {
            snprintf(v, sizeof(v), "ch %u, %d dBm", d.channel, d.rssi);
            draw::keyValue(g, x, y, "Access point", v);
            y += kStep;
        }
        draw::keyValue(g, x, y, "Name/host", d.key);

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        g.drawString("Tap to go back to the list", area.x + area.w / 2, area.y + area.h - 8);
    }

    ListLayout list_;
    bool detail_ = false;
    bool searching_ = false;
    int selected_ = -1;
    uint32_t lastDraw_ = 0;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoopmaxScreen;
MANTIS_SCREEN(LoopmaxScreen)

#endif  // MANTIS_HAS_DISPLAY
