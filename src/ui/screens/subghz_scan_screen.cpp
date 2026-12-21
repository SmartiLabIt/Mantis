// Mantis - screen "Frequency scan": sweep the common Sub-GHz bands and show RSSI per band, to find
// which frequency a remote transmits on - hold the remote down while it scans and its band reads
// strongest. Drives the CC1101 on the C5 over the link. "Use peak" sets the Read / Replay frequency.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/link/link.h"  // c5::subghzScan - the CC1101 is on the C5
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/ui.h"  // openScreenTitled - jump to Read / Replay at the found frequency

namespace mantis::ui {

namespace {

class SubghzScanScreen : public Screen {
public:
    const char* title() const override { return "Frequency scan"; }
    const char* subtitle() const override { return "Find a remote's band"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Sub-GHz"; }
    const char* icon() const override { return "monitor"; }
    uint32_t requiredCaps() const override { return hal::CapSubghz; }
    uint16_t order() const override { return 141; }  // just after Read / Replay within the Sub-GHz section

    void enter() override {
        lastReq_ = 0;  // request a sweep at once in update()
        havePeak_ = false;
    }

    // The sweep keeps the shared SPI bus from the W5500; bring the wired Ethernet back up on the way out.
    void leave() override { c5::ethUp(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastReq_ >= 600) {  // keep sweeping for a live view
            lastReq_ = now;
            c5::requestSubghzScan();
        }
        if (c5::subghzScanMs() != shownMs_) {  // a fresh sweep arrived
            shownMs_ = c5::subghzScanMs();
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        list_.place(a);
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const c5::SubghzScanResult& s = c5::subghzScan();
        char buf[48];

        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Frequency scan", x, static_cast<int16_t>(a.y + 8));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, "Hold your remote down", x, static_cast<int16_t>(a.y + 28),
                     static_cast<int16_t>(a.w - 24));

        if (c5::subghzScanMs() == 0 || s.count == 0) {
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, "Scanning...", x, static_cast<int16_t>(a.y + a.h / 2 - 20),
                         static_cast<int16_t>(a.w - 24));
            draw::button(g, list_.button(0, 1), "Use peak", false);
            return;
        }

        // The peak band (strongest RSSI) is the remote's likely frequency.
        int peak = 0;
        for (int i = 1; i < s.count; ++i)
            if (s.rssi[i] > s.rssi[peak]) peak = i;

        // Bar chart, one bar per band.
        const int16_t gx = static_cast<int16_t>(a.x + 14);
        const int16_t gw = static_cast<int16_t>(a.w - 28);
        const int16_t gTop = static_cast<int16_t>(a.y + 50);
        const int16_t gBot = static_cast<int16_t>(a.y + a.h - 92);
        const int16_t gh = static_cast<int16_t>(gBot - gTop);
        g.drawFastHLine(gx, gBot, gw, theme::kSeparator);
        const int n = s.count;
        const int16_t slot = static_cast<int16_t>(gw / n);
        const int16_t bw = static_cast<int16_t>(slot - 4);
        for (int i = 0; i < n; ++i) {
            int pct = (static_cast<int>(s.rssi[i]) + 110) * 100 / 90;  // ~-110..-20 dBm -> 0..100
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            const int16_t bh = static_cast<int16_t>(gh * pct / 100);
            const int16_t bx = static_cast<int16_t>(gx + i * slot + 2);
            const uint16_t col = (i == peak) ? theme::kAccent : theme::kBlue;
            if (bh > 0) g.fillRect(bx, static_cast<int16_t>(gBot - bh), bw, bh, col);
            g.setFont(theme::kFontTiny);
            g.setTextColor(i == peak ? theme::kAccent : theme::kTextFaint);
            g.setTextDatum(lgfx::textdatum_t::top_center);
            snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(s.freq[i] / 1000000));
            g.drawString(buf, static_cast<int16_t>(bx + bw / 2), static_cast<int16_t>(gBot + 3));
        }

        // Peak readout.
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        snprintf(buf, sizeof(buf), "%.2f MHz", s.freq[peak] / 1000000.0);
        g.drawString(buf, x, static_cast<int16_t>(gBot + 18));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        snprintf(buf, sizeof(buf), "%d dBm", s.rssi[peak]);
        g.drawString(buf, static_cast<int16_t>(a.x + a.w - 12), static_cast<int16_t>(gBot + 22));

        peakFreq_ = s.freq[peak];
        havePeak_ = true;
        draw::button(g, list_.button(0, 1), "Use peak", true);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        list_.place(a);
        if (havePeak_ && list_.button(0, 1).contains(tx, ty)) {
            c5::subghzSetFreq(peakFreq_);          // set the band...
            openScreenTitled("Read / Replay");     // ...and jump to capture there (leaving stops the scan,
            return true;                           // so this frequency is the last one set and it sticks)
        }
        return false;
    }

private:
    ListLayout list_;
    uint32_t lastReq_ = 0;
    uint32_t shownMs_ = 0;
    uint32_t peakFreq_ = 433920000u;
    bool havePeak_ = false;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::SubghzScanScreen;
MANTIS_SCREEN(SubghzScanScreen)

#endif  // MANTIS_HAS_DISPLAY
