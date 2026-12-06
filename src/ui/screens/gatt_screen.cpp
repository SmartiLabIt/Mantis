// Mantis - screen "GATT": connect to a BLE device and list its services and characteristics.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/worker.h"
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

// The background job: connect to the picked device and read its services. BLEClient::connect is
// synchronous and can take seconds, so it runs on the worker task, not the UI loop.
uint8_t g_jobAddr[6] = {};
uint8_t g_jobType = 0;
char g_jobStatus[48] = "";
void gattJob() { gatt::explore(g_jobAddr, g_jobType, g_jobStatus, sizeof(g_jobStatus)); }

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
        if (connecting_) {
            if (worker::consumeDone()) {  // the background connect finished
                connecting_ = false;
                snprintf(status_, sizeof(status_), "%s", g_jobStatus);
                results_ = true;
                list_.reset();
            }
            return true;  // keep the spinner animating, and redraw on completion
        }
        const uint32_t now = millis();
        if (now - lastDraw_ < 1000) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (connecting_) {
            drawBusy(g, area);
            return;
        }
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
        memcpy(g_jobAddr, d->addr, 6);  // the connect runs on the background task
        g_jobType = d->addrType;
        if (worker::start(&gattJob)) connecting_ = true;
        return true;
    }

    void drawBusy(Gfx& g, const Rect& area) {
        draw::spinner(g, area.x + area.w / 2, area.y + area.h / 2 - 24, 14, theme::kAccent);
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString("Connecting...", area.x + area.w / 2, area.y + area.h / 2 + 18);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("working - just a few seconds", area.x + area.w / 2, area.y + area.h / 2 + 40);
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
        // A readable label: the 16-bit short form (0x180F) for a standard UUID, else the full one.
        char label[40];
        const uint16_t u = gatt::shortUuid(nd.uuid);
        if (u != 0) snprintf(label, sizeof(label), "0x%04X", u);
        else snprintf(label, sizeof(label), "%s", nd.uuid);

        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (nd.level == 0) {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kAccent);
            draw::fitted(g, nd.name[0] ? nd.name : "Custom service", r.x + 8, r.y + 4, static_cast<int16_t>(r.w - 16));
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, label, r.x + 8, r.y + 21, static_cast<int16_t>(r.w - 16));
        } else {
            char props[24];
            gatt::propsText(nd.props, props, sizeof(props));
            g.setFont(theme::kFontSmall);
            const int16_t pw = props[0] ? static_cast<int16_t>(g.textWidth(props) + 14) : 0;
            if (props[0]) {  // properties on the right
                g.setTextColor(theme::kCyan);
                g.setTextDatum(lgfx::textdatum_t::top_right);
                g.drawString(props, static_cast<int16_t>(r.x + r.w - 8), r.y + 12);
            }
            // name (or the short UUID), left, fitted so it never runs under the properties
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::fitted(g, nd.name[0] ? nd.name : label, r.x + 20, r.y + 4, static_cast<int16_t>(r.w - 28 - pw));
            if (nd.name[0]) {  // the UUID below, only when a name is shown above it
                g.setFont(theme::kFontSmall);
                g.setTextColor(theme::kTextDim);
                g.setTextDatum(lgfx::textdatum_t::top_left);
                draw::fitted(g, label, r.x + 20, r.y + 21, static_cast<int16_t>(r.w - 28));
            }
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
    bool connecting_ = false;
    uint32_t lastDraw_ = 0;
    char status_[48] = "";
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::GattScreen;
MANTIS_SCREEN(GattScreen)

#endif  // MANTIS_HAS_DISPLAY
