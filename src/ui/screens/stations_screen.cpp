// Mantis - screen "Devices": the Wi-Fi client devices around, from the station tracker.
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
#include "tools/stations/stations.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 3000;

class StationsScreen : public Screen {
public:
    const char* title() const override { return "Devices"; }
    const char* subtitle() const override { return "Wi-Fi clients nearby"; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "device"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    uint16_t order() const override { return 150; }

    void enter() override {
        detail_ = false;
        list_.reset();
        if (c5::available()) c5::requestStations();  // the C5 is the Wi-Fi radio - ask it
        else stations::start();
    }
    void leave() override { stations::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < (c5::scanning() ? 150u : 1000u)) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (detail_) drawDetail(g, area);
        else drawList(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (detail_) {
            detail_ = false;
            return true;
        }
        const int n = stations::count();
        if (list_.button(0, 4).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 4).contains(x, y)) return list_.page(+1, n);
        if (c5::scanning()) return true;  // scan in flight: Scan/Save and row-select are disabled
        if (list_.button(2, 4).contains(x, y)) {
            if (c5::available()) c5::requestStations();  // re-scan on the C5
            else if (stations::running()) stations::stop();
            else stations::start();
            return true;
        }
        if (list_.button(3, 4).contains(x, y)) {
            char path[64];
            if (stations::save(path, sizeof(path))) {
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
        memcpy(selected_, stations::at(i).mac, 6);
        detail_ = true;
        return true;
    }

private:
    void drawList(Gfx& g) {
        const int n = stations::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        char text[64];
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setTextColor(theme::kAccent);
            g.drawString(message_, h.x + 8, h.y + h.h / 2);
        } else {
            int fresh = 0;
            for (int i = 0; i < n; ++i) fresh += stations::fresh(stations::at(i)) ? 1 : 0;
            const bool c5on = c5::available();
            snprintf(text, sizeof(text), "%s  %d device%s",
                     c5on ? "C5 radio" : stations::running() ? "Listening..." : "Paused", fresh,
                     fresh == 1 ? "" : "s");
            g.setTextColor(c5on || stations::running() ? theme::kText : theme::kTextDim);
            g.drawString(text, h.x + 8, h.y + h.h / 2);
        }
        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            const char* msg = c5::available() ? "Tracking on the C5 (~8 s)..."
                              : stations::running() ? "Listening for devices..." : "No devices.";
            draw::fitted(g, msg, r.x + 8, r.y + 8, static_cast<int16_t>(r.w - 16));
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), stations::at(list_.first() + v));
        }
        if (c5::scanning()) draw::busySpinner(g, list_.header());
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 4), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 4), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 4), stations::running() ? "Stop" : "Scan", !c5::scanning());
        draw::button(g, list_.button(3, 4), "Save", sdcard::mounted() && n > 0 && !c5::scanning());
    }

    void drawRow(Gfx& g, const Rect& r, const stations::Station& s) {
        const bool fresh = stations::fresh(s);
        char text[72];
        const char* maker = s.randomMac ? "random MAC" : stations::vendor(s);
        snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", s.mac[0], s.mac[1], s.mac[2], s.mac[3], s.mac[4],
                 s.mac[5]);
        g.setFont(theme::kFontBold);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(fresh ? theme::kText : theme::kTextFaint);
        draw::fitted(g, text, r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 62));
        if (s.hasAp) snprintf(text, sizeof(text), "%s - joined to a network", maker);
        else if (s.probe[0]) snprintf(text, sizeof(text), "%s - wants \"%s\"", maker, s.probe);
        else snprintf(text, sizeof(text), "%s", maker);
        g.setFont(theme::kFontSmall);
        g.setTextColor(!fresh ? theme::kTextFaint : s.randomMac ? theme::kTextDim : theme::kCyan);
        draw::fitted(g, text, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 62));
        snprintf(text, sizeof(text), "%d", s.rssi);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(fresh ? theme::kText : theme::kTextFaint);
        g.drawString(text, r.x + r.w - 4, r.y + 20);
        draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), s.rssi, !fresh);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        const stations::Station* s = nullptr;
        for (int i = 0; i < stations::count(); ++i) {
            if (memcmp(stations::at(i).mac, selected_, 6) == 0) s = &stations::at(i);
        }
        if (s == nullptr) {
            detail_ = false;
            drawList(g);
            return;
        }
        const int16_t x = 12;
        int16_t y = area.y + 10;
        char v[48];
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", s->mac[0], s->mac[1], s->mac[2], s->mac[3], s->mac[4],
                 s->mac[5]);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(v, x, y);
        y += 26;
        constexpr int16_t kStep = 21;
        draw::keyValue(g, x, y, "Address", s->randomMac ? "random (private)" : "real");
        y += kStep;
        draw::keyValue(g, x, y, "Maker", s->randomMac ? "hidden" : stations::vendor(*s));
        y += kStep;
        snprintf(v, sizeof(v), "%d dBm, best %d", s->rssi, s->bestRssi);
        draw::keyValue(g, x, y, "Signal", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u", s->channel);
        draw::keyValue(g, x, y, "Channel", v);
        y += kStep;
        if (s->hasAp) {
            snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", s->bssid[0], s->bssid[1], s->bssid[2], s->bssid[3],
                     s->bssid[4], s->bssid[5]);
            draw::keyValue(g, x, y, "Joined to", v);
            y += kStep;
        }
        if (s->probe[0]) {
            draw::keyValue(g, x, y, "Looking for", s->probe);
            y += kStep;
        }
        snprintf(v, sizeof(v), "%lu", static_cast<unsigned long>(s->packets));
        draw::keyValue(g, x, y, "Frames", v);
        y += kStep;
        agoText(s->firstSeen, v, sizeof(v));
        draw::keyValue(g, x, y, "First seen", v);
        y += kStep;
        agoText(s->lastSeen, v, sizeof(v));
        draw::keyValue(g, x, y, "Last seen", v);

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        g.drawString("Tap to go back to the list", area.x + area.w / 2, area.y + area.h - 8);
    }

    ListLayout list_;
    bool detail_ = false;
    uint8_t selected_[6] = {};
    uint32_t lastDraw_ = 0;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::StationsScreen;
MANTIS_SCREEN(StationsScreen)

#endif  // MANTIS_HAS_DISPLAY
