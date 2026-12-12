// Mantis - screen "2.4 GHz": nRF24 band-activity spectrum, one bar per channel.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/nrf24/nrf24.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

uint16_t barColour(uint8_t level) {
    if (level >= 170) return theme::kError;
    if (level >= 85) return theme::kWarning;
    return theme::kAccent;
}

class Nrf24Screen : public Screen {
public:
    const char* title() const override { return "Scan"; }
    const char* subtitle() const override { return "2.4 GHz band activity"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "nRF24"; }  // the nRF24 module hub
    const char* icon() const override { return "monitor"; }
    uint32_t requiredCaps() const override { return hal::CapNrf24; }
    uint16_t order() const override { return 110; }

    void enter() override { nrf24::start(); }
    void leave() override { nrf24::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 200) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        const int16_t x = static_cast<int16_t>(a.x + 12);

        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("2.4 GHz activity", x, static_cast<int16_t>(a.y + 8));

        // Jammer warning: broadband interference lights up most of the band at once.
        const bool jam = nrf24::present() && nrf24::spectrum().jammerSuspected();
        if (jam) {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kError);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString("JAMMER?", static_cast<int16_t>(a.x + a.w - 12), static_cast<int16_t>(a.y + 8));
        }

        if (!nrf24::present()) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kError);
            draw::fitted(g, "No radio on SPI (check wiring)", x, static_cast<int16_t>(a.y + a.h / 2),
                         static_cast<int16_t>(a.w - 24));
            return;
        }

        const nrf24::Spectrum& s = nrf24::spectrum();

        // Graph box.
        const int16_t gx = static_cast<int16_t>(a.x + 10);
        const int16_t gw = static_cast<int16_t>(a.w - 20);
        const int16_t gTop = static_cast<int16_t>(a.y + 34);
        const int16_t gBot = static_cast<int16_t>(a.y + a.h - 56);
        const int16_t gh = static_cast<int16_t>(gBot - gTop);
        const int span = nrf24::kChannels - 1;
        auto channelX = [&](int c) {
            return static_cast<int16_t>(gx + static_cast<int>(c) * (gw - 1) / span);
        };
        g.drawFastHLine(gx, gBot, gw, theme::kSeparator);

        // Dotted markers where Wi-Fi channels 1, 6 and 11 sit (nRF channels 12, 37, 62).
        const int wifiMark[3] = {12, 37, 62};
        for (int i = 0; i < 3; ++i) {
            const int16_t mx = channelX(wifiMark[i]);
            for (int16_t yy = gTop; yy < gBot; yy = static_cast<int16_t>(yy + 4))
                g.drawPixel(mx, yy, theme::kSeparator);
        }

        // Activity bars.
        for (int c = 0; c < nrf24::kChannels; ++c) {
            const uint8_t lvl = s.level(c);
            if (lvl == 0) continue;
            const int16_t bh = static_cast<int16_t>(static_cast<int>(lvl) * gh / 255);
            g.drawFastVLine(channelX(c), static_cast<int16_t>(gBot - bh), bh, barColour(lvl));
        }

        // Stats.
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        char line[44];
        const int peak = s.peakChannel();
        if (peak >= 0) {
            const int wifi = nrf24::Spectrum::wifiChannel(peak);
            if (wifi > 0)
                snprintf(line, sizeof(line), "peak ch%d  %d MHz  (Wi-Fi %d)", peak, 2400 + peak, wifi);
            else
                snprintf(line, sizeof(line), "peak ch%d  %d MHz", peak, 2400 + peak);
        } else {
            snprintf(line, sizeof(line), "scanning...");
        }
        draw::fitted(g, line, x, static_cast<int16_t>(gBot + 8), static_cast<int16_t>(a.w - 24));
        snprintf(line, sizeof(line), "active %d   sweeps %lu", s.activeCount(1),
                 static_cast<unsigned long>(nrf24::sweeps()));
        g.drawString(line, x, static_cast<int16_t>(gBot + 24));
        if (jam) {
            g.setTextColor(theme::kError);
            snprintf(line, sizeof(line), "broadband interference - possible jammer");
            draw::fitted(g, line, x, static_cast<int16_t>(gBot + 40), static_cast<int16_t>(a.w - 24));
        } else {
            g.setTextColor(theme::kSeparator);
            g.drawString("markers = Wi-Fi ch 1 / 6 / 11", x, static_cast<int16_t>(gBot + 40));
        }
    }

private:
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::Nrf24Screen;
MANTIS_SCREEN(Nrf24Screen)

#endif  // MANTIS_HAS_DISPLAY
