// Mantis - screen "Deauth": deauthentication and WPA-handshake capture, from the device.
//
// For AUTHORIZED testing of your own network. You pick a target from the networks the scanner has
// seen; the screen warns before it transmits. See docs/responsible-use.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/deauth/deauth.h"
#include "tools/link/link.h"
#include "tools/wifiscan/wifiscan.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

enum class View { Pick, Confirm, Running };

class DeauthScreen : public Screen {
public:
    const char* title() const override { return "Deauth"; }
    const char* shortTitle() const override { return "Deauth"; }
    const char* subtitle() const override { return "Deauth / handshake - your networks only"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Attack"; }
    const char* icon() const override { return "attack"; }
    uint16_t order() const override { return 400; }

    void enter() override {
        if (deauth::busy()) {
            view_ = View::Running;
        } else {
            view_ = View::Pick;
            list_.reset();
            if (c5::available()) c5::requestWifi();  // pick targets from the C5's radio (5 GHz included)
            else wifiscan::start();
        }
    }
    void leave() override {
        wifiscan::stop();
        deauth::stop();  // never leave an attack running after you navigate away
    }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < (c5::scanning() ? 150u : 500u)) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        if (view_ == View::Running || deauth::busy()) {
            view_ = View::Running;
            drawRunning(g, area);
        } else if (view_ == View::Confirm) {
            drawConfirm(g, area);
        } else {
            drawPick(g, area);
        }
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        if (view_ == View::Running) return tapRunning(x, y, area);
        if (view_ == View::Confirm) return tapConfirm(x, y, area);
        return tapPick(x, y, area);
    }

private:
    // ---- pick a target ------------------------------------------------------------------------

    void drawPick(Gfx& g, const Rect& area) {
        list_.place(area);
        const int n = wifiscan::count();
        list_.clamp(n);
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kWarning);
        g.drawString("Pick YOUR network to test", h.x + 8, h.y + h.h / 2);

        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            const Rect r = list_.row(0);
            g.drawString("Scanning for networks...", r.x + 8, r.y + 8);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            drawRow(g, list_.row(v), wifiscan::at(list_.first() + v));
        }
        if (c5::scanning()) draw::busySpinner(g, h);
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), "Rescan", !c5::scanning());
    }

    void drawRow(Gfx& g, const Rect& r, const wifiscan::Network& net) {
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        draw::fitted(g, net.ssid[0] ? net.ssid : "(hidden)", r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 60));
        char text[48];
        snprintf(text, sizeof(text), "ch %u   %s", net.channel, wifiscan::authName(net.auth));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString(text, r.x + 8, r.y + 20);
        snprintf(text, sizeof(text), "%d", net.rssi);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(theme::kText);
        g.drawString(text, r.x + r.w - 4, r.y + 20);
        draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 24), static_cast<int16_t>(r.y + 17), net.rssi, false);
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    bool tapPick(int16_t x, int16_t y, const Rect& area) {
        list_.place(area);
        const int n = wifiscan::count();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (c5::scanning()) return true;  // scan in flight: Rescan and row-select are disabled
        if (list_.button(2, 3).contains(x, y)) {
            if (c5::available()) c5::requestWifi();
            else {
                wifiscan::clear();
                wifiscan::start();
            }
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0) return false;
        target_ = wifiscan::at(i);
        view_ = View::Confirm;
        return true;
    }

    // ---- confirm ------------------------------------------------------------------------------

    Rect deauthButton(const Rect& a) const { return {12, static_cast<int16_t>(a.y + a.h - 112), static_cast<int16_t>(a.w - 24), 42}; }
    Rect handshakeButton(const Rect& a) const { return {12, static_cast<int16_t>(a.y + a.h - 64), static_cast<int16_t>(a.w - 24), 42}; }

    void drawConfirm(Gfx& g, const Rect& a) {
        const int16_t x = 12;
        int16_t y = a.y + 16;
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kTextDim);
        g.drawString("Target", x, y);
        y += 18;
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        draw::fitted(g, target_.ssid[0] ? target_.ssid : "(hidden)", x, y, static_cast<int16_t>(a.w - 2 * x));
        y += 24;
        char v[48];
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", target_.bssid[0], target_.bssid[1], target_.bssid[2],
                 target_.bssid[3], target_.bssid[4], target_.bssid[5]);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString(v, x, y);
        y += 17;
        snprintf(v, sizeof(v), "channel %u   %s", target_.channel, wifiscan::authName(target_.auth));
        g.drawString(v, x, y);

        draw::button(g, deauthButton(a), "Deauth 10 s");
        draw::button(g, handshakeButton(a), sdcard::mounted() ? "Capture handshake" : "Handshake (needs SD)",
                     sdcard::mounted());

        // A small, discreet reminder at the bottom.
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        g.setTextColor(theme::kTextDim);
        g.drawString("Only your own networks", a.x + a.w / 2, a.y + a.h - 14);
        g.drawString("Back arrow to cancel", a.x + a.w / 2, a.y + a.h - 2);
    }

    bool tapConfirm(int16_t x, int16_t y, const Rect& a) {
        if (deauthButton(a).contains(x, y)) {
            wifiscan::stop();
            deauth::start(target_.bssid, nullptr, 10);
            view_ = View::Running;
            return true;
        }
        if (sdcard::mounted() && handshakeButton(a).contains(x, y)) {
            wifiscan::stop();
            deauth::startHandshake(target_.bssid, 3);
            view_ = View::Running;
            return true;
        }
        return false;
    }

    // ---- running ------------------------------------------------------------------------------

    Rect actionButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 52), static_cast<int16_t>(a.w - 24), 40};
    }

    void drawRunning(Gfx& g, const Rect& a) {
        const int16_t x = 12;
        int16_t y = a.y + 12;
        const deauth::State st = deauth::state();
        char v[48];

        // A status chip: a filled rounded rectangle with the state, red while transmitting.
        const char* what = st == deauth::State::Deauth      ? "Deauthing"
                           : st == deauth::State::Kicking   ? "Kicking clients"
                           : st == deauth::State::Listening ? "Listening"
                                                            : "Finished";
        const uint16_t col = st == deauth::State::Idle ? theme::kAccent : theme::kError;
        g.setFont(theme::kFontBold);
        const int16_t cw = g.textWidth(what) + 20;
        g.fillRoundRect(x, y, cw, 22, 4, col);
        g.setTextColor(theme::kOnAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(what, x + cw / 2, y + 12);
        y += 32;

        // Target and live figures, as label / value rows.
        draw::keyValue(g, x, y, "Network", deauth::targetSsid()[0] ? deauth::targetSsid() : "(hidden)");
        y += 22;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", deauth::targetBssid()[0], deauth::targetBssid()[1],
                 deauth::targetBssid()[2], deauth::targetBssid()[3], deauth::targetBssid()[4], deauth::targetBssid()[5]);
        draw::keyValue(g, x, y, "BSSID", v);
        y += 22;
        snprintf(v, sizeof(v), "%u", deauth::targetChannel());
        draw::keyValue(g, x, y, "Channel", v);
        y += 22;

        if (st == deauth::State::Deauth) {
            snprintf(v, sizeof(v), "%lu", static_cast<unsigned long>(deauth::framesSent()));
            draw::keyValue(g, x, y, "Frames", v);
            y += 22;
            snprintf(v, sizeof(v), "%lu s", static_cast<unsigned long>(deauth::secondsLeft()));
            draw::keyValue(g, x, y, "Time left", v);
        } else if (st == deauth::State::Kicking) {
            draw::keyValue(g, x, y, "Phase", "kicking the clients");
        } else if (st == deauth::State::Listening) {
            snprintf(v, sizeof(v), "%lu s", static_cast<unsigned long>(deauth::secondsLeft()));
            draw::keyValue(g, x, y, "Time left", v);
            y += 22;
            const uint32_t e = deauth::handshakeEapol();
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("Handshake", x, y);
            snprintf(v, sizeof(v), "%lu / 4 frames", static_cast<unsigned long>(e));
            g.setTextColor(e >= 4 ? theme::kAccent : theme::kText);
            g.drawString(v, x + 78, y);
        } else if (deauth::handshakeDone()) {
            draw::keyValue(g, x, y, "Result", deauth::handshakeCaptured() ? "handshake captured" : "no handshake");
            y += 22;
            snprintf(v, sizeof(v), "%lu", static_cast<unsigned long>(deauth::handshakeEapol()));
            draw::keyValue(g, x, y, "EAPOL", v);
            y += 22;
            const char* p = deauth::handshakePath();
            const char* name = strrchr(p, '/');
            draw::keyValue(g, x, y, "Saved", name ? name + 1 : p);
        }

        draw::button(g, actionButton(a), deauth::busy() ? "Stop" : "Back to list");
    }

    bool tapRunning(int16_t x, int16_t y, const Rect& a) {
        if (!actionButton(a).contains(x, y)) return false;
        if (deauth::busy()) {
            deauth::stop();
        } else {
            view_ = View::Pick;
            list_.reset();
            if (c5::available()) c5::requestWifi();
            else wifiscan::start();
        }
        return true;
    }

    View view_ = View::Pick;
    wifiscan::Network target_ {};
    ListLayout list_;
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::DeauthScreen;
MANTIS_SCREEN(DeauthScreen)

#endif  // MANTIS_HAS_DISPLAY
