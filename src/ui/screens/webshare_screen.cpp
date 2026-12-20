// Mantis - screen "Web Browser": share the SD card over Wi-Fi (the webshare tool).
//
// Shows the access point name and password and the address to open, with one button to start or stop
// the AP and the web file server. Reached from Utilities and from the SD card screen. See
// src/tools/webshare/webshare.h and docs/tools/webshare.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/webshare/webshare.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class WebshareScreen : public Screen {
public:
    const char* title() const override { return "Web Browser"; }
    const char* subtitle() const override { return "Share the SD card over Wi-Fi"; }
    const char* shortTitle() const override { return "Web"; }
    const char* group() const override { return "Utilities"; }
    const char* icon() const override { return "device"; }
    uint32_t requiredCaps() const override { return hal::CapSdCard | hal::CapWifi24; }
    uint16_t order() const override { return 15; }

    bool update() override {  // once a second: the client count and status change
        const uint32_t now = millis();
        if (now - last_ < 1000) return false;
        last_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        const int16_t x = 12;
        const int16_t w = static_cast<int16_t>(a.w - 24);

        if (!sdcard::mounted()) {
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("No SD card.", x, static_cast<int16_t>(a.y + 16));
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "Insert a card and mount it (System > Storage > SD card), then come back to "
                             "share it over Wi-Fi.",
                          x, static_cast<int16_t>(a.y + 44), w, 16);
            return;
        }

        const bool on = webshare::active();
        int16_t y = static_cast<int16_t>(a.y + 12);

        g.setFont(theme::kFontText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(on ? theme::kAccent : theme::kTextDim);
        g.drawString(on ? "Sharing is ON" : "Sharing is OFF", x, y);
        y += 26;

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        y = draw::wrapped(g,
                          on ? "Join the Wi-Fi below, then open the address in a browser: explore, "
                               "download, delete and format the card."
                             : "Starts a Wi-Fi access point and a web page to browse the SD card from a "
                               "phone or PC a metre away - no need to pull the card.",
                          x, y, w, 16);
        y += 8;

        draw::keyValue(g, x, y, "Network", webshare::ssid());
        y += 22;
        draw::keyValue(g, x, y, "Password", webshare::password());
        y += 22;
        draw::keyValue(g, x, y, "Address", webshare::url());
        y += 22;
        if (on) {
            char v[16];
            snprintf(v, sizeof(v), "%d", webshare::clients());
            draw::keyValue(g, x, y, "Connected", v);
            y += 22;
        }

        draw::button(g, actionButton(a), on ? "Stop sharing" : "Start sharing");
    }

    bool tap(int16_t x, int16_t y, const Rect& a) override {
        if (!sdcard::mounted()) return false;
        if (actionButton(a).contains(x, y)) {
            if (webshare::active()) webshare::stop();
            else webshare::start();
            return true;
        }
        return false;
    }

private:
    Rect actionButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 52), static_cast<int16_t>(a.w - 24), 40};
    }

    uint32_t last_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::WebshareScreen;
MANTIS_SCREEN(WebshareScreen)

#endif  // MANTIS_HAS_DISPLAY
