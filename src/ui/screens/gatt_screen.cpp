// Mantis - screen "GATT": connect to a BLE device and list its services and characteristics.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "mantis_gatt.h"
#include "tools/blescan/blescan.h"
#include "tools/gatt/gatt.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

int freshAt(int want, const blescan::Device** out) {
    int seen = 0;
    const int n = blescan::count();
    for (int i = 0; i < n; ++i) {
        const blescan::Device& d = blescan::at(i);
        if (!blescan::fresh(d)) continue;
        if (seen == want) {
            *out = &d;
            return 1;
        }
        ++seen;
    }
    return 0;
}

int freshCount() {
    int n = 0;
    const int total = blescan::count();
    for (int i = 0; i < total; ++i) {
        if (blescan::fresh(blescan::at(i))) ++n;
    }
    return n;
}

class GattScreen : public Screen {
public:
    const char* title() const override { return "GATT"; }
    const char* subtitle() const override { return "Connect to a device, list its services"; }
    const char* group() const override { return "Bluetooth"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "search"; }
    uint32_t requiredCaps() const override { return hal::CapBle; }
    uint16_t order() const override { return 220; }

    void enter() override {
        results_ = false;
        list_.reset();
        blescan::start();
    }
    void leave() override { blescan::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 1000) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (results_) drawResults(g);
        else drawPick(g);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (results_) return tapResults(x, y);
        return tapPick(x, y);
    }

private:
    void drawPick(Gfx& g) {
        const int n = freshCount();
        list_.clamp(n);
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kText);
        g.drawString("Pick a device to connect to", h.x + 8, h.y + h.h / 2);
        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("Scanning...", list_.row(0).x + 8, list_.row(0).y + 8);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            const blescan::Device* d = nullptr;
            if (!freshAt(list_.first() + v, &d)) continue;
            const Rect r = list_.row(v);
            char addr[20];
            snprintf(addr, sizeof(addr), "%02X:%02X:%02X:%02X:%02X:%02X", d->addr[0], d->addr[1], d->addr[2],
                     d->addr[3], d->addr[4], d->addr[5]);
            g.setFont(theme::kFontBold);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kText);
            draw::fitted(g, d->name[0] ? d->name : addr, r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 60));
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, d->name[0] ? addr : (d->vendor[0] ? d->vendor : "device"), r.x + 8, r.y + 20,
                         static_cast<int16_t>(r.w - 60));
            char t[12];
            snprintf(t, sizeof(t), "%d", d->rssi);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.setTextColor(theme::kText);
            g.drawString(t, r.x + r.w - 4, r.y + 20);
            g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
        }
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), "Rescan");
    }

    bool tapPick(int16_t x, int16_t y) {
        const int n = freshCount();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
            blescan::clear();
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0) return false;
        const blescan::Device* d = nullptr;
        if (!freshAt(i, &d)) return false;
        uint8_t addr[6], type = d->addrType;
        memcpy(addr, d->addr, 6);
        gatt::explore(addr, type, status_, sizeof(status_));  // blocks a few seconds
        results_ = true;
        list_.reset();
        return true;
    }

    void drawResults(Gfx& g) {
        const int n = gatt::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(n > 0 ? theme::kText : theme::kWarning);
        draw::fitted(g, n > 0 ? status_ : (status_[0] ? status_ : "no services"), h.x + 8, h.y + h.h / 2,
                     static_cast<int16_t>(h.w - 16));
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawNode(g, list_.row(v), gatt::node(list_.first() + v));
        }
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), "Back");
    }

    void drawNode(Gfx& g, const Rect& r, const gatt::Node& nd) {
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (nd.level == 0) {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kAccent);
            draw::fitted(g, nd.name[0] ? nd.name : "Service", r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 16));
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, nd.uuid, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 16));
        } else {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kText);
            draw::fitted(g, nd.name[0] ? nd.name : nd.uuid, r.x + 20, r.y + 3, static_cast<int16_t>(r.w - 90));
            char props[24];
            gatt::propsText(nd.props, props, sizeof(props));
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.setTextColor(theme::kCyan);
            g.drawString(props, r.x + r.w - 8, r.y + 6);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::fitted(g, nd.name[0] ? nd.uuid : "characteristic", r.x + 20, r.y + 20,
                         static_cast<int16_t>(r.w - 28));
        }
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    bool tapResults(int16_t x, int16_t y) {
        const int n = gatt::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
            results_ = false;
            list_.reset();
            blescan::start();
            return true;
        }
        return false;
    }

    ListLayout list_;
    bool results_ = false;
    uint32_t lastDraw_ = 0;
    char status_[48] = "";
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::GattScreen;
MANTIS_SCREEN(GattScreen)

#endif  // MANTIS_HAS_DISPLAY
