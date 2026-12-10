// Mantis - screen "Probes": the networks the devices around are looking for.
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
#include "tools/probes/probes.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 3000;

class ProbesScreen : public Screen {
public:
    const char* title() const override { return "Probes"; }
    const char* subtitle() const override { return "Networks devices look for"; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "search"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    uint16_t order() const override { return 170; }

    void enter() override {
        detail_ = false;
        list_.reset();
        if (c5::available()) c5::requestProbes();  // the C5 is the Wi-Fi radio - ask it
        else probes::start();
    }
    void leave() override { probes::stop(); }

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
        const int n = probes::count();
        if (list_.button(0, 4).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 4).contains(x, y)) return list_.page(+1, n);
        if (c5::scanning()) return true;  // scan in flight: Scan/Save and row-select are disabled
        if (list_.button(2, 4).contains(x, y)) {
            if (c5::available()) c5::requestProbes();  // re-scan on the C5
            else if (probes::running()) probes::stop();
            else probes::start();
            return true;
        }
        if (list_.button(3, 4).contains(x, y)) {
            char path[64];
            if (probes::save(path, sizeof(path))) {
                const char* name = strrchr(path, '/');
                snprintf(message_, sizeof(message_), "Saved %s", name ? name + 1 : path);
            } else {
                snprintf(message_, sizeof(message_), sdcard::mounted() ? "Could not save" : "No SD card");
            }
            messageAt_ = millis();
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0 || i >= n) return false;
        strncpy(selected_, probes::at(i).ssid, sizeof(selected_) - 1);
        selected_[sizeof(selected_) - 1] = '\0';
        detail_ = true;
        return true;
    }

private:
    void drawList(Gfx& g) {
        const int n = probes::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        char text[64];
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setTextColor(theme::kAccent);
            g.drawString(message_, h.x + 8, h.y + h.h / 2);
        } else {
            const bool c5on = c5::available();
            snprintf(text, sizeof(text), "%s  %d network%s",
                     c5on ? "C5 radio" : probes::running() ? "Listening..." : "Paused", n, n == 1 ? "" : "s");
            g.setTextColor(c5on || probes::running() ? theme::kText : theme::kTextDim);
            g.drawString(text, h.x + 8, h.y + h.h / 2);
        }
        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            const char* msg = c5::available() ? "Listening on the C5 (~8 s)..."
                              : probes::running() ? "Listening for probe requests..." : "Nothing yet.";
            draw::wrapped(g, msg, r.x + 8, r.y + 8, static_cast<int16_t>(r.w - 16), 18);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), probes::at(list_.first() + v));
        }
        if (c5::scanning()) draw::busySpinner(g, list_.header());
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 4), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 4), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 4), probes::running() ? "Stop" : "Scan", !c5::scanning());
        draw::button(g, list_.button(3, 4), "Save", sdcard::mounted() && n > 0 && !c5::scanning());
    }

    void drawRow(Gfx& g, const Rect& r, const probes::Probe& p) {
        const bool fresh = probes::fresh(p);
        g.setFont(theme::kFontBold);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(!fresh ? theme::kTextFaint : p.ssid[0] ? theme::kText : theme::kTextDim);
        draw::fitted(g, p.ssid[0] ? p.ssid : "(no name - scanning)", r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 70));
        char text[32];
        snprintf(text, sizeof(text), "%u device%s%s   %lu asks", p.devices, p.devices == 1 ? "" : "s",
                 p.devices >= 4 ? "+" : "", static_cast<unsigned long>(p.requests));
        g.setFont(theme::kFontSmall);
        g.setTextColor(fresh ? theme::kTextDim : theme::kTextFaint);
        g.drawString(text, r.x + 8, r.y + 20);
        snprintf(text, sizeof(text), "%d", p.bestRssi);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(fresh ? theme::kText : theme::kTextFaint);
        g.drawString(text, r.x + r.w - 4, r.y + 20);
        draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), p.bestRssi, !fresh);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        const probes::Probe* p = nullptr;
        for (int i = 0; i < probes::count(); ++i) {
            if (strcmp(probes::at(i).ssid, selected_) == 0) p = &probes::at(i);
        }
        if (p == nullptr) {
            detail_ = false;
            drawList(g);
            return;
        }
        const int16_t x = 12;
        int16_t y = area.y + 10;
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, p->ssid[0] ? p->ssid : "(no name - just scanning)", x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 28;
        constexpr int16_t kStep = 21;
        char v[32];
        snprintf(v, sizeof(v), "%u%s", p->devices, p->devices >= 4 ? "+" : "");
        draw::keyValue(g, x, y, "Devices", v);
        y += kStep;
        snprintf(v, sizeof(v), "%lu", static_cast<unsigned long>(p->requests));
        draw::keyValue(g, x, y, "Requests", v);
        y += kStep;
        snprintf(v, sizeof(v), "%d dBm", p->bestRssi);
        draw::keyValue(g, x, y, "Best signal", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u", p->channel);
        draw::keyValue(g, x, y, "Last channel", v);
        y += kStep;
        agoText(p->firstSeen, v, sizeof(v));
        draw::keyValue(g, x, y, "First seen", v);
        y += kStep;
        agoText(p->lastSeen, v, sizeof(v));
        draw::keyValue(g, x, y, "Last seen", v);
        y += kStep + 6;
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, "A device nearby remembers this network", x, y, static_cast<int16_t>(area.w - 2 * x));
        g.drawString("and is looking for it.", x, y + 14);

        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        g.drawString("Tap to go back to the list", area.x + area.w / 2, area.y + area.h - 8);
    }

    ListLayout list_;
    bool detail_ = false;
    char selected_[33] = "";
    uint32_t lastDraw_ = 0;
    char message_[80] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::ProbesScreen;
MANTIS_SCREEN(ProbesScreen)

#endif  // MANTIS_HAS_DISPLAY
