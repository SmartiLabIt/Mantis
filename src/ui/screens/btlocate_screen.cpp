// Mantis - screen "Tag Locate": find one Bluetooth tracker by its signal, with a large meter.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/blescan/blescan.h"
#include "tools/btlocate/btlocate.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

uint16_t colourFor(int rssi) {
    if (rssi >= -55) return theme::kAccent;
    if (rssi >= -70) return theme::kWarning;
    return theme::kError;
}

const char* wordFor(int rssi) {
    if (rssi >= -48) return "Very close";
    if (rssi >= -58) return "Close";
    if (rssi >= -68) return "Near";
    if (rssi >= -80) return "Far";
    return "Very far";
}

// The fresh trackers blescan currently sees, as pick candidates.
int trackerAt(int want, const blescan::Device** out) {
    int seen = 0;
    const int n = blescan::count();
    for (int i = 0; i < n; ++i) {
        const blescan::Device& d = blescan::at(i);
        if (d.tracker == nullptr || !blescan::fresh(d)) continue;
        if (seen == want) {
            *out = &d;
            return 1;
        }
        ++seen;
    }
    return 0;
}

int trackerCount() {
    int n = 0;
    const int total = blescan::count();
    for (int i = 0; i < total; ++i) {
        const blescan::Device& d = blescan::at(i);
        if (d.tracker != nullptr && blescan::fresh(d)) ++n;
    }
    return n;
}

class BtLocateScreen : public Screen {
public:
    const char* title() const override { return "Tag Locate"; }
    const char* subtitle() const override { return "Find a tracker by its signal"; }
    const char* group() const override { return "Bluetooth"; }
    const char* section() const override { return "Defense"; }
    const char* icon() const override { return "locate"; }
    uint32_t requiredCaps() const override { return hal::CapBle; }
    uint16_t order() const override { return 240; }

    void enter() override {
        hunting_ = btlocate::running();
        if (!hunting_) {
            list_.reset();
            blescan::start();
        }
        shown_ = 0;
    }
    void leave() override {
        blescan::stop();
        btlocate::stop();
    }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 250) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        if (hunting_) drawMeter(g, area);
        else drawPick(g, area);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        if (hunting_) return tapMeter(x, y, area);
        return tapPick(x, y, area);
    }

private:
    // ---- pick ---------------------------------------------------------------------------------

    void drawPick(Gfx& g, const Rect& area) {
        list_.place(area);
        const int n = trackerCount();
        list_.clamp(n);
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kText);
        g.drawString("Pick a tracker to find", h.x + 8, h.y + h.h / 2);
        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "No trackers in range. Open the Trackers screen first to find one to follow.",
                          list_.row(0).x + 8, list_.row(0).y + 8, static_cast<int16_t>(list_.row(0).w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            const blescan::Device* d = nullptr;
            if (!trackerAt(list_.first() + v, &d)) continue;
            const Rect r = list_.row(v);
            g.setFont(theme::kFontBold);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kText);
            draw::fitted(g, d->tracker, r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 60));
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, d->name[0] ? d->name : "(no name)", r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 60));
            char t[16];
            snprintf(t, sizeof(t), "%d", d->rssi);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.setTextColor(theme::kText);
            g.drawString(t, r.x + r.w - 4, r.y + 20);
            draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), d->rssi, false);
            g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
        }
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), "Rescan");
    }

    bool tapPick(int16_t x, int16_t y, const Rect& area) {
        list_.place(area);
        const int n = trackerCount();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
            blescan::clear();
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0) return false;
        const blescan::Device* d = nullptr;
        if (!trackerAt(i, &d)) return false;
        char label[24];
        snprintf(label, sizeof(label), "%s", d->tracker);
        btlocate::start(d->addr, label);  // keeps the scanner running and sets the observer
        hunting_ = true;
        shown_ = 0;
        return true;
    }

    // ---- meter --------------------------------------------------------------------------------

    Rect backButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 52), static_cast<int16_t>(a.w - 24), 40};
    }

    void drawMeter(Gfx& g, const Rect& a) {
        const int16_t cx = a.x + a.w / 2;
        const bool heard = btlocate::heard();
        const int r = btlocate::rssi();

        g.setFont(theme::kFontText);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_center);
        draw::fitted(g, btlocate::label(), cx, a.y + 8, static_cast<int16_t>(a.w - 20));

        if (!heard) {
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            g.drawString("Searching...", cx, a.y + a.h / 2 - 10);
            g.setFont(theme::kFontSmall);
            g.drawString("out of range, or moved away", cx, a.y + a.h / 2 + 12);
            draw::button(g, backButton(a), "Back to list");
            return;
        }

        const uint16_t col = colourFor(r);
        char v[16];
        snprintf(v, sizeof(v), "%d", r);
        g.setFont(theme::kFontTitle);
        g.setTextColor(col);
        g.setTextDatum(lgfx::textdatum_t::top_center);
        g.drawString(v, cx, a.y + 34);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("dBm", cx, a.y + 74);

        g.setFont(theme::kFontText);
        g.setTextColor(col);
        g.setTextDatum(lgfx::textdatum_t::top_center);
        g.drawString(wordFor(r), cx, a.y + 92);
        if (shown_ != 0) {
            const int16_t ax = static_cast<int16_t>(cx + g.textWidth(wordFor(r)) / 2 + 14);
            if (r > shown_ + 2) g.fillTriangle(ax, a.y + 100, ax - 6, a.y + 108, ax + 6, a.y + 108, theme::kAccent);
            else if (r < shown_ - 2) g.fillTriangle(ax, a.y + 108, ax - 6, a.y + 100, ax + 6, a.y + 100, theme::kError);
        }
        shown_ = static_cast<int8_t>(r);

        const int16_t bx = a.x + 16, bw = a.w - 32;
        const int16_t by = a.y + 124, bh = 24;
        int pct = (r + 90) * 100 / 60;
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        g.drawRoundRect(bx, by, bw, bh, 4, theme::kSeparator);
        g.fillRoundRect(static_cast<int16_t>(bx + 2), static_cast<int16_t>(by + 2),
                        static_cast<int16_t>((bw - 4) * pct / 100), static_cast<int16_t>(bh - 4), 3, col);

        int16_t y = by + bh + 12;
        snprintf(v, sizeof(v), "%d dBm", btlocate::best());
        draw::keyValue(g, 16, y, "Best (closest)", v);
        y += 22;
        const uint8_t* ad = btlocate::addr();
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", ad[0], ad[1], ad[2], ad[3], ad[4], ad[5]);
        draw::keyValue(g, 16, y, "Address", v);

        draw::button(g, backButton(a), "Back to list");
    }

    bool tapMeter(int16_t x, int16_t y, const Rect& a) {
        if (!backButton(a).contains(x, y)) return false;
        btlocate::stop();
        hunting_ = false;
        list_.reset();
        blescan::start();
        return true;
    }

    ListLayout list_;
    bool hunting_ = false;
    int8_t shown_ = 0;
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::BtLocateScreen;
MANTIS_SCREEN(BtLocateScreen)

#endif  // MANTIS_HAS_DISPLAY
