// Mantis - screen "Channels": 2.4 GHz channel congestion, as a bar per channel.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/channels/channels.h"
#include "tools/link/link.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

uint16_t congestionColour(int score, int maxScore) {
    if (maxScore <= 0) return theme::kTextDim;
    const int pct = score * 100 / maxScore;
    if (pct < 40) return theme::kCyan;
    if (pct < 75) return theme::kWarning;
    return theme::kError;
}

class ChannelsScreen : public Screen {
public:
    const char* title() const override { return "Channels"; }
    const char* subtitle() const override { return "2.4 GHz channel congestion"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "monitor"; }
    uint16_t order() const override { return 190; }

    void enter() override {
        if (c5::available()) c5::requestWifi();  // channels is a view over the scan - fill it from the C5
        else channels::start();
        channels::refresh();
    }
    void leave() override { channels::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < (c5::scanning() ? 150u : 1500u)) return false;
        lastDraw_ = now;
        channels::refresh();
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        const int best = channels::best();
        const int maxC = channels::maxCount();
        const int maxS = channels::maxScore();

        // Header: best channel on the left, the Stop/Scan button on the right.
        g.setFont(theme::kFontBold);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kAccent);
        char text[40];
        snprintf(text, sizeof(text), "Best channel: %d", best);
        g.drawString(text, area.x + 10, area.y + 8);

        button_ = Rect{static_cast<int16_t>(area.x + area.w - 76), static_cast<int16_t>(area.y + 4), 68, 26};
        const bool c5on = c5::available();
        const bool scanning = c5::scanning();
        draw::button(g, button_, (!c5on && channels::running()) ? "Stop" : "Scan", !scanning);
        if (scanning) draw::spinner(g, static_cast<int16_t>(area.x + area.w - 96), static_cast<int16_t>(area.y + 17), 6,
                                    theme::kAccent);

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, c5on ? "Networks per channel (C5)" : channels::running() ? "Networks per channel" : "Paused",
                     area.x + 10, area.y + 32, static_cast<int16_t>(area.w - 20));

        // Bar chart of channels 1..13, using the whole lower area.
        const int16_t pad = 6;
        const int16_t chartX = static_cast<int16_t>(area.x + pad);
        const int16_t chartW = static_cast<int16_t>(area.w - 2 * pad);
        const int16_t slot = static_cast<int16_t>(chartW / channels::kChannels24);
        const int16_t barW = static_cast<int16_t>(slot - 3);
        const int16_t chartBottom = static_cast<int16_t>(area.y + area.h - 26);
        const int16_t chartTop = static_cast<int16_t>(area.y + 54);
        const int16_t chartH = static_cast<int16_t>(chartBottom - chartTop);

        g.drawFastHLine(chartX, chartBottom, chartW, theme::kSeparator);
        for (int c = 1; c <= channels::kChannels24; ++c) {
            const int cnt = channels::countOn(c);
            int16_t h = maxC > 0 ? static_cast<int16_t>(static_cast<int>(cnt) * chartH / maxC) : 0;
            if (cnt > 0 && h < 3) h = 3;  // a visible stub for a busy channel
            const int16_t x = static_cast<int16_t>(chartX + (c - 1) * slot + 1);
            const int16_t top = static_cast<int16_t>(chartBottom - h);
            const uint16_t col = c == best ? theme::kAccent : congestionColour(channels::score(c), maxS);
            if (h > 0) g.fillRect(x, top, barW, h, col);

            if (cnt > 0) {  // count on top of the bar
                g.setFont(theme::kFontSmall);
                g.setTextColor(col);
                g.setTextDatum(lgfx::textdatum_t::bottom_center);
                snprintf(text, sizeof(text), "%d", cnt);
                g.drawString(text, static_cast<int16_t>(x + barW / 2), static_cast<int16_t>(top - 1));
            }
            g.setFont(&lgfx::fonts::Font0);  // channel number below the axis: a narrow font so 10-13 do not touch
            g.setTextColor(c == best ? theme::kAccent : theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_center);
            snprintf(text, sizeof(text), "%d", c);
            g.drawString(text, static_cast<int16_t>(x + barW / 2), static_cast<int16_t>(chartBottom + 3));
        }
    }

    bool tap(int16_t x, int16_t y, const Rect&) override {
        if (button_.contains(x, y)) {
            if (c5::scanning()) return true;  // a scan is already in flight: the button is disabled
            if (c5::available()) c5::requestWifi();  // re-scan on the C5
            else if (channels::running()) channels::stop();
            else channels::start();
            return true;
        }
        return false;
    }

private:
    uint32_t lastDraw_ = 0;
    Rect button_ {0, 0, 0, 0};
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::ChannelsScreen;
MANTIS_SCREEN(ChannelsScreen)

#endif  // MANTIS_HAS_DISPLAY
