// Mantis - screen "Bluetooth": the devices heard by the Bluetooth LE scanner, trackers first.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/blescan/blescan.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 3000;

// First line of a row: the name, or what the device is.
void primaryText(const blescan::Device& d, char* buf, size_t size) {
    if (d.name[0]) snprintf(buf, size, "%s", d.name);
    else if (d.tracker) snprintf(buf, size, "%s", d.tracker);
    else if (d.kind[0]) snprintf(buf, size, "%s", d.kind);
    else if (d.vendor[0]) snprintf(buf, size, "%s device", d.vendor);
    else snprintf(buf, size, "%02X:%02X:%02X:%02X:%02X:%02X", d.addr[0], d.addr[1], d.addr[2], d.addr[3], d.addr[4],
                  d.addr[5]);
}

class BleScreen : public Screen {
public:
    const char* title() const override { return "Bluetooth"; }
    const char* subtitle() const override { return "Devices and trackers nearby"; }
    uint32_t requiredCaps() const override { return hal::CapBle; }
    const char* group() const override { return "Bluetooth"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "bluetooth"; }
    uint16_t order() const override { return 200; }

    void enter() override {
        detail_ = false;
        list_.reset();
        blescan::start();
    }
    void leave() override { blescan::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 1000) return false;  // the list changes all the time: once a second
        lastDraw_ = now;
        return true;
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
        const int n = blescan::count();
        if (list_.button(0, 4).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 4).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 4).contains(x, y)) {
            if (blescan::running()) blescan::stop();
            else blescan::start();
            return true;
        }
        if (list_.button(3, 4).contains(x, y)) {
            char path[64];
            if (blescan::save(path, sizeof(path))) {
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
        memcpy(selected_, blescan::at(i).addr, 6);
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
        const int n = blescan::count();
        list_.clamp(n);
        char text[64];
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            drawHeader(g, message_, theme::kAccent);
        } else {
            int fresh = 0;
            for (int i = 0; i < n; ++i) fresh += blescan::fresh(blescan::at(i)) ? 1 : 0;
            const int t = blescan::trackers();
            snprintf(text, sizeof(text), "%s  %d device%s, %d tracker%s", blescan::running() ? "Listening..." : "Paused",
                     fresh, fresh == 1 ? "" : "s", t, t == 1 ? "" : "s");
            drawHeader(g, text, t ? theme::kWarning : (blescan::running() ? theme::kText : theme::kTextDim));
        }

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::wrapped(g, blescan::running() ? "Listening to the advertisements..." : "No devices.", r.x + 8,
                          r.y + 8, static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), blescan::at(list_.first() + v));
        }

        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 4), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 4), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 4), blescan::running() ? "Stop" : "Scan");
        draw::button(g, list_.button(3, 4), "Save", sdcard::mounted() && n > 0);
    }

    void drawRow(Gfx& g, const Rect& r, const blescan::Device& d) {
        const bool fresh = blescan::fresh(d);
        char text[48];
        primaryText(d, text, sizeof(text));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(!fresh ? theme::kTextFaint : d.tracker ? theme::kWarning : theme::kText);
        draw::fitted(g, text, r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 62));

        if (d.tracker) {
            snprintf(text, sizeof(text), "Tracker%s", d.separated ? ", away from owner" : "");
        } else if (d.name[0] && (d.vendor[0] || d.kind[0])) {
            snprintf(text, sizeof(text), "%s%s%s", d.vendor, d.vendor[0] && d.kind[0] ? " " : "", d.kind);
        } else {
            snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", d.addr[0], d.addr[1], d.addr[2], d.addr[3],
                     d.addr[4], d.addr[5]);
        }
        g.setFont(theme::kFontSmall);
        g.setTextColor(!fresh ? theme::kTextFaint : (d.tracker && d.separated) ? theme::kError : theme::kTextDim);
        draw::fitted(g, text, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 62));

        snprintf(text, sizeof(text), "%d", d.rssi);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(fresh ? theme::kText : theme::kTextFaint);
        g.drawString(text, r.x + r.w - 4, r.y + 20);
        draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), d.rssi, !fresh);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        const blescan::Device* d = nullptr;
        for (int i = 0; i < blescan::count(); ++i) {
            if (memcmp(blescan::at(i).addr, selected_, 6) == 0) d = &blescan::at(i);
        }
        if (d == nullptr) {
            detail_ = false;
            drawList(g);
            return;
        }
        const int16_t x = 12;
        int16_t y = area.y + 10;
        char v[48];
        primaryText(*d, v, sizeof(v));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(d->tracker ? theme::kWarning : theme::kAccent);
        draw::fitted(g, v, x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 30;
        constexpr int16_t kStep = 21;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", d->addr[0], d->addr[1], d->addr[2], d->addr[3],
                 d->addr[4], d->addr[5]);
        draw::keyValue(g, x, y, "Address", v);
        y += kStep;
        draw::keyValue(g, x, y, "Type", blescan::addressKind(*d));
        y += kStep;
        snprintf(v, sizeof(v), "%d dBm, best %d", d->rssi, d->bestRssi);
        draw::keyValue(g, x, y, "Signal", v);
        y += kStep;
        if (d->tracker) {
            snprintf(v, sizeof(v), "%s%s", d->tracker, d->separated ? ", away" : "");
            draw::keyValue(g, x, y, "Tracker", v);
            y += kStep;
        }
        if (d->company != 0xFFFF) {
            snprintf(v, sizeof(v), "%s (0x%04X)", d->vendor[0] ? d->vendor : "?", d->company);
        } else {
            snprintf(v, sizeof(v), "%s", d->vendor[0] ? d->vendor : "unknown");
        }
        draw::keyValue(g, x, y, "Maker", v);
        y += kStep;
        if (d->kind[0]) {
            draw::keyValue(g, x, y, "Kind", d->kind);
            y += kStep;
        }
        if (d->serviceCount) {
            blescan::servicesText(*d, v, sizeof(v));
            draw::keyValue(g, x, y, "Services", v);
            y += kStep;
        }
        if (d->txPower != -128) {
            snprintf(v, sizeof(v), "%d dBm", d->txPower);
            draw::keyValue(g, x, y, "TX power", v);
            y += kStep;
        }
        agoText(d->firstSeen, v, sizeof(v));
        draw::keyValue(g, x, y, "First seen", v);
        y += kStep;
        agoText(d->lastSeen, v, sizeof(v));
        draw::keyValue(g, x, y, "Last seen", v);
        y += kStep;
        snprintf(v, sizeof(v), "%lu", static_cast<unsigned long>(d->heard));
        draw::keyValue(g, x, y, "Adverts", v);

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

using mantis::ui::BleScreen;
MANTIS_SCREEN(BleScreen)

#endif  // MANTIS_HAS_DISPLAY
