// Mantis - screen "Wi-Fi": the networks heard by the Wi-Fi scanner, and the details of one.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/link/link.h"
#include "tools/wifiscan/wifiscan.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 3000;

class WifiScreen : public Screen {
public:
    const char* title() const override { return "Wi-Fi"; }
    const char* subtitle() const override {
        return hal::has(hal::CapWifi5) ? "Networks nearby, 2.4 and 5 GHz" : "Networks nearby, 2.4 GHz";
    }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "wifi"; }
    uint16_t order() const override { return 100; }

    void enter() override {
        detail_ = false;
        list_.reset();
        if (c5::available()) c5::requestWifi();  // the C5 is the Wi-Fi radio - ask it to scan
        else wifiscan::start();
    }
    void leave() override { wifiscan::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (c5::scanning() && now - lastDraw_ > 150) {  // animate the scan spinner smoothly
            lastDraw_ = now;
            return true;
        }
        if (wifiscan::passes() != lastPasses_ || now - lastDraw_ > 1000) {
            lastPasses_ = wifiscan::passes();
            lastDraw_ = now;
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (detail_) {
            drawDetail(g, area);
        } else {
            drawList(g);
        }
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (detail_) {
            detail_ = false;
            return true;
        }
        const int n = wifiscan::count();
        if (list_.button(0, 4).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 4).contains(x, y)) return list_.page(+1, n);
        if (c5::scanning()) return true;  // a scan is in flight: the Scan/Save/row buttons are disabled
        if (list_.button(2, 4).contains(x, y)) {
            if (c5::available()) c5::requestWifi();  // re-scan on the C5
            else if (wifiscan::running()) wifiscan::stop();
            else wifiscan::start();
            return true;
        }
        if (list_.button(3, 4).contains(x, y)) {
            char path[64];
            if (wifiscan::save(path, sizeof(path))) {
                const char* name = strrchr(path, '/');
                snprintf(message_, sizeof(message_), "Saved %s", name ? name + 1 : path);
            } else {
                snprintf(message_, sizeof(message_), sdcard::mounted() ? "Could not save" : "No SD card");
            }
            messageAt_ = millis();
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0) return false;
        memcpy(selected_, wifiscan::at(i).bssid, 6);
        detail_ = true;
        return true;
    }

private:
    void drawHeader(Gfx& g, const char* text, uint16_t colour) {
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(colour);
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
    }

    void drawList(Gfx& g) {
        const int n = wifiscan::count();
        list_.clamp(n);
        char text[64];
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            drawHeader(g, message_, theme::kAccent);
        } else {
            int fresh = 0;
            for (int i = 0; i < n; ++i) fresh += wifiscan::fresh(wifiscan::at(i)) ? 1 : 0;
            if (c5::available()) {
                snprintf(text, sizeof(text), "C5 radio  %d network%s", fresh, fresh == 1 ? "" : "s");
                drawHeader(g, text, theme::kText);
            } else {
                snprintf(text, sizeof(text), "%s  %d network%s", wifiscan::running() ? "Listening..." : "Paused",
                         fresh, fresh == 1 ? "" : "s");
                drawHeader(g, text, wifiscan::running() ? theme::kText : theme::kTextDim);
            }
        }

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            const char* msg = c5::available() ? "Scanning on the C5 (~15 s)..."
                              : wifiscan::running() ? "Listening to the beacons," : "No networks.";
            draw::fitted(g, msg, r.x + 8, r.y + 8, static_cast<int16_t>(r.w - 16));
            if (!c5::available() && wifiscan::running())
                draw::fitted(g, "about two seconds a pass.", r.x + 8, r.y + 26, static_cast<int16_t>(r.w - 16));
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), wifiscan::at(list_.first() + v));
        }

        const bool scanning = c5::scanning();
        if (scanning) draw::busySpinner(g, list_.header());
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 4), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 4), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 4), wifiscan::running() ? "Stop" : "Scan", !scanning);
        draw::button(g, list_.button(3, 4), "Save", sdcard::mounted() && n > 0 && !scanning);
    }

    void drawRow(Gfx& g, const Rect& r, const wifiscan::Network& net) {
        const bool fresh = wifiscan::fresh(net);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(fresh ? theme::kText : theme::kTextFaint);
        draw::fitted(g, net.ssid[0] ? net.ssid : "(hidden)", r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 62));

        char text[48];
        snprintf(text, sizeof(text), "ch %u   %s", net.channel, wifiscan::authName(net.auth));
        g.setFont(theme::kFontSmall);
        const bool open = net.auth == 0;
        g.setTextColor(!fresh ? theme::kTextFaint : open ? theme::kWarning : theme::kTextDim);
        g.drawString(text, r.x + 8, r.y + 20);

        snprintf(text, sizeof(text), "%d", net.rssi);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(fresh ? theme::kText : theme::kTextFaint);
        g.drawString(text, r.x + r.w - 4, r.y + 20);
        draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), net.rssi, !fresh);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        const wifiscan::Network* net = nullptr;
        for (int i = 0; i < wifiscan::count(); ++i) {
            if (memcmp(wifiscan::at(i).bssid, selected_, 6) == 0) net = &wifiscan::at(i);
        }
        if (net == nullptr) {  // dropped from the table
            detail_ = false;
            drawList(g);
            return;
        }
        const int16_t x = 12;
        int16_t y = area.y + 10;
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        draw::fitted(g, net->ssid[0] ? net->ssid : "(hidden network)", x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 30;
        constexpr int16_t kStep = 21;
        char v[48];
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", net->bssid[0], net->bssid[1], net->bssid[2],
                 net->bssid[3], net->bssid[4], net->bssid[5]);
        draw::keyValue(g, x, y, "BSSID", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u, %s", net->channel, wifiscan::band(net->channel));
        draw::keyValue(g, x, y, "Channel", v);
        y += kStep;
        snprintf(v, sizeof(v), "%d dBm, best %d", net->rssi, net->bestRssi);
        draw::keyValue(g, x, y, "Signal", v);
        y += kStep;
        draw::keyValue(g, x, y, "Security", wifiscan::authName(net->auth));
        y += kStep;
        wifiscan::phyText(net->phy, v, sizeof(v));
        draw::keyValue(g, x, y, "Standard", v[0] ? v : "?");
        y += kStep;
        draw::keyValue(g, x, y, "WPS", net->wps ? "yes" : "no");
        y += kStep;
        agoText(net->firstSeen, v, sizeof(v));
        draw::keyValue(g, x, y, "First seen", v);
        y += kStep;
        agoText(net->lastSeen, v, sizeof(v));
        draw::keyValue(g, x, y, "Last seen", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u pass%s", net->heard, net->heard == 1 ? "" : "es");
        draw::keyValue(g, x, y, "Heard in", v);

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        g.drawString("Tap to go back to the list", area.x + area.w / 2, area.y + area.h - 8);
    }

    ListLayout list_;
    bool detail_ = false;
    uint8_t selected_[6] = {};
    uint32_t lastPasses_ = 0;
    uint32_t lastDraw_ = 0;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::WifiScreen;
MANTIS_SCREEN(WifiScreen)

#endif  // MANTIS_HAS_DISPLAY
