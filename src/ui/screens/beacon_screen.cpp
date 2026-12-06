// Mantis - screen "Beacons": decoded iBeacon and Eddystone beacons nearby.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/beacon/beacon.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

void uuidText(const uint8_t* u, char* buf, size_t size) {
    snprintf(buf, size, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", u[0], u[1], u[2],
             u[3], u[4], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
}

class BeaconScreen : public Screen {
public:
    const char* title() const override { return "Beacons"; }
    const char* subtitle() const override { return "iBeacon and Eddystone nearby"; }
    uint32_t requiredCaps() const override { return hal::CapBle; }
    const char* group() const override { return "Bluetooth"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "bluetooth"; }
    uint16_t order() const override { return 210; }

    void enter() override {
        detail_ = false;
        list_.reset();
        beacon::start();
    }
    void leave() override { beacon::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 1000) return false;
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
        const int n = beacon::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
            if (beacon::running()) beacon::stop();
            else beacon::start();
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0 || i >= n) return false;
        selected_ = i;
        detail_ = true;
        return true;
    }

private:
    void rowText(const beacon::Beacon& b, char* buf, size_t size) {
        switch (b.type) {
            case beacon::Type::IBeacon:
                snprintf(buf, size, "%02x%02x…%02x%02x  maj %u  min %u", b.uuid[0], b.uuid[1], b.uuid[14], b.uuid[15],
                         b.major, b.minor);
                break;
            case beacon::Type::EddystoneURL:
                snprintf(buf, size, "%s", b.url);
                break;
            case beacon::Type::EddystoneUID:
                snprintf(buf, size, "%02x%02x…%02x%02x / %02x%02x%02x%02x%02x%02x", b.nid[0], b.nid[1], b.nid[8],
                         b.nid[9], b.bid[0], b.bid[1], b.bid[2], b.bid[3], b.bid[4], b.bid[5]);
                break;
            case beacon::Type::EddystoneTLM:
                snprintf(buf, size, "telemetry");
                break;
            case beacon::Type::None:
                buf[0] = '\0';
                break;
        }
    }

    void drawList(Gfx& g) {
        const int n = beacon::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        char text[64];
        snprintf(text, sizeof(text), "%s  %d beacon%s", beacon::running() ? "Scanning..." : "Paused", n,
                 n == 1 ? "" : "s");
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(n > 0 ? theme::kText : theme::kTextDim);
        draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));

        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::fitted(g, beacon::running() ? "No beacons yet. Scanning..." : "No beacons.", r.x + 8, r.y + 8,
                         static_cast<int16_t>(r.w - 16));
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), beacon::at(list_.first() + v));
        }

        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), beacon::running() ? "Stop" : "Scan");
    }

    void drawRow(Gfx& g, const Rect& r, const beacon::Sighting& s) {
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kCyan);
        draw::fitted(g, beacon::typeName(s.beacon.type), r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 60));

        char text[64];
        rowText(s.beacon, text, sizeof(text));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, text, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 60));

        snprintf(text, sizeof(text), "%d", s.rssi);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(theme::kText);
        g.drawString(text, r.x + r.w - 6, r.y + 10);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        if (selected_ < 0 || selected_ >= beacon::count()) {
            detail_ = false;
            drawList(g);
            return;
        }
        const beacon::Sighting& s = beacon::at(selected_);
        const beacon::Beacon& b = s.beacon;
        const int16_t x = 12;
        int16_t y = area.y + 10;
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kCyan);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(beacon::typeName(b.type), x, y);
        y += 26;

        constexpr int16_t kStep = 21;
        char v[48];
        if (b.type == beacon::Type::IBeacon) {
            char u[40];
            uuidText(b.uuid, u, sizeof(u));
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString("UUID", x, y);
            y += 16;
            g.setTextColor(theme::kText);
            draw::fitted(g, u, x, y, static_cast<int16_t>(area.w - 2 * x));
            y += 22;
            snprintf(v, sizeof(v), "%u", b.major);
            draw::keyValue(g, x, y, "Major", v);
            y += kStep;
            snprintf(v, sizeof(v), "%u", b.minor);
            draw::keyValue(g, x, y, "Minor", v);
            y += kStep;
        } else if (b.type == beacon::Type::EddystoneURL) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString("URL", x, y);
            y += 16;
            g.setTextColor(theme::kText);
            draw::fitted(g, b.url, x, y, static_cast<int16_t>(area.w - 2 * x));
            y += 22;
        } else if (b.type == beacon::Type::EddystoneUID) {
            snprintf(v, sizeof(v), "%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x", b.nid[0], b.nid[1], b.nid[2], b.nid[3],
                     b.nid[4], b.nid[5], b.nid[6], b.nid[7], b.nid[8], b.nid[9]);
            draw::keyValue(g, x, y, "Namespace", v);
            y += kStep;
            snprintf(v, sizeof(v), "%02x%02x%02x%02x%02x%02x", b.bid[0], b.bid[1], b.bid[2], b.bid[3], b.bid[4],
                     b.bid[5]);
            draw::keyValue(g, x, y, "Instance", v);
            y += kStep;
        }
        if (b.txPower != 0) {
            snprintf(v, sizeof(v), "%d dBm @ 1 m", b.txPower);
            draw::keyValue(g, x, y, "Tx power", v);
            y += kStep;
        }
        snprintf(v, sizeof(v), "%d dBm", s.rssi);
        draw::keyValue(g, x, y, "Signal", v);

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        g.drawString("Tap to go back to the list", area.x + area.w / 2, area.y + area.h - 8);
    }

    ListLayout list_;
    bool detail_ = false;
    int selected_ = -1;
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::BeaconScreen;
MANTIS_SCREEN(BeaconScreen)

#endif  // MANTIS_HAS_DISPLAY
