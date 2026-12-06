// Mantis - screen "Handshakes": the WPA handshakes and PMKIDs the sniffer has captured.
//
// Receive only; for auditing networks you own or are authorized to test. See docs/tools/eapol.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/eapol/eapol.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 3000;

const char* stateText(const eapol::Handshakes::Record& r) {
    const bool full = r.hasAnonce && r.hasM2;
    if (r.hasPmkid && full) return "PMKID + handshake";
    if (full) return "Full handshake";
    if (r.hasPmkid) return "PMKID";
    if (r.hasAnonce) return "M1 (need M2)";
    if (r.hasM2) return "M2 (need M1)";
    return "partial";
}

class EapolScreen : public Screen {
public:
    const char* title() const override { return "Handshakes"; }
    const char* shortTitle() const override { return "WPA"; }
    const char* subtitle() const override { return "WPA handshake / PMKID capture"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Attack"; }
    const char* icon() const override { return "monitor"; }
    uint16_t order() const override { return 420; }

    void enter() override {
        detail_ = false;
        list_.reset();
        eapol::start();
    }
    void leave() override { eapol::stop(); }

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
        const int n = eapol::captureCount();
        if (list_.button(0, 4).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 4).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 4).contains(x, y)) {
            if (eapol::running()) eapol::stop();
            else eapol::start();
            return true;
        }
        if (list_.button(3, 4).contains(x, y)) {
            char path[64];
            if (eapol::save(path, sizeof(path))) {
                const char* name = strrchr(path, '/');
                snprintf(message_, sizeof(message_), "Saved %s", name ? name + 1 : path);
            } else if (!sdcard::mounted()) {
                snprintf(message_, sizeof(message_), "No SD card");
            } else {
                snprintf(message_, sizeof(message_), "Nothing ready (scan for the name)");
            }
            messageAt_ = millis();
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0) return false;
        selected_ = i;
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
        const int n = eapol::captureCount();
        list_.clamp(n);
        char text[72];
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            drawHeader(g, message_, theme::kAccent);
        } else {
            const int ready = eapol::crackableCount();
            snprintf(text, sizeof(text), "%s  ch %u  %d found, %d ready",
                     eapol::running() ? "Listening..." : "Paused", eapol::channel(), n, ready);
            drawHeader(g, text, ready > 0 ? theme::kAccent : (eapol::running() ? theme::kText : theme::kTextDim));
        }

        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            draw::fitted(g, eapol::running() ? "Waiting for a handshake..." : "Nothing captured.", r.x + 8, r.y + 8,
                         static_cast<int16_t>(r.w - 16));
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), eapol::capture(list_.first() + v));
        }

        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 4), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 4), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 4), eapol::running() ? "Stop" : "Scan");
        draw::button(g, list_.button(3, 4), "Save", sdcard::mounted() && eapol::crackableCount() > 0);
    }

    void drawRow(Gfx& g, const Rect& r, const eapol::Handshakes::Record& d) {
        const bool ready = d.hasPmkid || (d.hasAnonce && d.hasM2);
        char text[48];
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(d.essid[0] ? theme::kText : theme::kTextDim);
        draw::fitted(g, d.essid[0] ? d.essid : "(ssid unknown)", r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 70));

        g.setFont(theme::kFontSmall);
        g.setTextColor(ready ? theme::kAccent : theme::kTextDim);
        draw::fitted(g, stateText(d), r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 70));

        snprintf(text, sizeof(text), "ch %u", d.channel);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(theme::kTextDim);
        g.drawString(text, r.x + r.w - 6, r.y + 20);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    void drawDetail(Gfx& g, const Rect& area) {
        if (selected_ < 0 || selected_ >= eapol::captureCount()) {
            detail_ = false;
            drawList(g);
            return;
        }
        const eapol::Handshakes::Record& d = eapol::capture(selected_);
        const int16_t x = 12;
        int16_t y = area.y + 10;
        char v[48];
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        draw::fitted(g, d.essid[0] ? d.essid : "(ssid unknown)", x, y, static_cast<int16_t>(area.w - 2 * x));
        y += 30;
        constexpr int16_t kStep = 21;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", d.ap[0], d.ap[1], d.ap[2], d.ap[3], d.ap[4], d.ap[5]);
        draw::keyValue(g, x, y, "Access point", v);
        y += kStep;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", d.sta[0], d.sta[1], d.sta[2], d.sta[3], d.sta[4],
                 d.sta[5]);
        draw::keyValue(g, x, y, "Client", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u", d.channel);
        draw::keyValue(g, x, y, "Channel", v);
        y += kStep;
        draw::keyValue(g, x, y, "Captured", stateText(d));
        y += kStep;
        draw::keyValue(g, x, y, "PMKID", d.hasPmkid ? "yes" : "no");
        y += kStep;
        draw::keyValue(g, x, y, "Handshake", (d.hasAnonce && d.hasM2) ? "M1 + M2" : d.hasAnonce ? "M1" : d.hasM2 ? "M2" : "no");
        y += kStep;
        const char* key = d.keyVersion == 1 ? "WPA (TKIP)" : d.keyVersion == 2 ? "WPA2 (CCMP)" : d.keyVersion == 3 ? "AES-CMAC" : "?";
        draw::keyValue(g, x, y, "Key type", key);

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        g.drawString("Tap to go back to the list", area.x + area.w / 2, area.y + area.h - 8);
    }

    ListLayout list_;
    bool detail_ = false;
    int selected_ = -1;
    uint32_t lastDraw_ = 0;
    char message_[72] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::EapolScreen;
MANTIS_SCREEN(EapolScreen)

#endif  // MANTIS_HAS_DISPLAY
