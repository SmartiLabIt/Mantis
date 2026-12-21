// Mantis - screen "LoRa": passive LoRa activity monitor on the SX1262 (on the C5, driven over the
// link). Shows the live RSSI of the chosen frequency, a rolling noise floor / peak, a channel-busy
// percentage, a recent-activity sparkline, and a count of any LoRa frames demodulated at SF7/BW125.
// The frequency is selectable (EU 868, US 915, 433...), so the tool is not tied to one region. Receive
// only - no transmit. The first of the planned LoRa tools (see docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/link/link.h"  // c5::loraMon* - the SX1262 is on the C5
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

// Frequencies (Hz) the Freq button cycles. The EU868 band first (868.1/868.3/868.5 and the common
// Meshtastic default 869.525), then 915 (US/AU ISM) and 433 for a look at the lower band.
constexpr uint32_t kFreqPresets[] = {868100000u, 868300000u, 868500000u, 869525000u, 915000000u, 433000000u};
constexpr int kFreqCount = static_cast<int>(sizeof(kFreqPresets) / sizeof(kFreqPresets[0]));

class LoraMonitorScreen : public Screen {
public:
    const char* title() const override { return "Monitor"; }
    const char* subtitle() const override { return "Passive activity (RSSI)"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 150; }  // the LoRa section sits after Sub-GHz, before Storage

    void enter() override {
        histN_ = 0;
        histHead_ = 0;
        shownMs_ = 0;
        c5::loraMonStart(kFreqPresets[freqIdx_]);
        lastStartMs_ = millis();
    }

    // The SX1262 and the W5500 share the one SPI bus on the C5. Monitoring takes it from the wired
    // Ethernet, so stop the monitor and bring the Ethernet back up on the way out (the LAN icon returns).
    void leave() override {
        c5::loraMonStop();
        c5::ethUp();
    }

    bool update() override {
        const uint32_t now = millis();
        bool redraw = false;
        const uint32_t ms = c5::loraStatusMs();
        if (ms != shownMs_) {
            shownMs_ = ms;
            const link::LoraStatus& s = c5::loraStatus();
            if (s.running) {
                hist_[histHead_] = s.rssiNow;
                histHead_ = (histHead_ + 1) % kHist;
                if (histN_ < kHist) ++histN_;
            }
            for (int i = 0; i < kFreqCount; ++i)
                if (kFreqPresets[i] == s.freqHz) { freqIdx_ = i; break; }
            redraw = true;
        }
        // Re-arm if the monitor never answered or the stream stalled (e.g. the C5 took the bus back).
        if (c5::available() && now - lastStartMs_ > 2500 && (shownMs_ == 0 || now - shownMs_ > 2500)) {
            c5::loraMonStart(kFreqPresets[freqIdx_]);
            lastStartMs_ = now;
            redraw = true;
        }
        return redraw;
    }

    void draw(Gfx& g, const Rect& a) override {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 2 * (x - a.x));
        const link::LoraStatus& s = c5::loraStatus();
        const bool haveData = c5::loraStatusMs() != 0;
        char buf[56];

        // Band label + big frequency.
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        g.drawString("FREQUENCY", x, static_cast<int16_t>(a.y + 6));
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        const uint32_t fhz = haveData ? s.freqHz : kFreqPresets[freqIdx_];
        snprintf(buf, sizeof(buf), "%.3f MHz", fhz / 1000000.0);
        g.drawString(buf, x, static_cast<int16_t>(a.y + 24));

        // Presence / current RSSI, top right.
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        const int16_t rrx = static_cast<int16_t>(a.x + a.w - 12);
        if (!haveData) {
            g.setTextColor(theme::kTextDim);
            g.drawString("link...", rrx, static_cast<int16_t>(a.y + 24));
        } else if (!s.present) {
            g.setTextColor(theme::kError);
            g.drawString("no SX1262", rrx, static_cast<int16_t>(a.y + 24));
        } else {
            g.setTextColor(theme::kText);
            snprintf(buf, sizeof(buf), "%d dBm", s.rssiNow);
            g.drawString(buf, rrx, static_cast<int16_t>(a.y + 24));
        }

        // Live RSSI bar (-130..-30 dBm), with the current level filled.
        int16_t y = static_cast<int16_t>(a.y + 52);
        g.drawRoundRect(x, y, bw, 10, 3, theme::kSeparator);
        if (haveData && s.present) {
            int pct = s.rssiNow + 130;  // -130..-30 dBm -> 0..100
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            const int16_t fill = static_cast<int16_t>((bw - 4) * pct / 100);
            if (fill > 0)
                g.fillRoundRect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), fill, 6, 2,
                                theme::kAccent);
        }

        // Floor / peak / busy line.
        y = static_cast<int16_t>(y + 18);
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        if (haveData && s.present) {
            snprintf(buf, sizeof(buf), "floor %d  peak %d  busy %u%%", s.rssiFloor, s.rssiPeak, s.busyPct);
            g.drawString(buf, x, y);
        } else {
            g.drawString(haveData ? "radio not answering" : "starting monitor...", x, y);
        }

        // Activity sparkline: the recent RSSI history scaled -130..-40 dBm.
        y = static_cast<int16_t>(y + 18);
        const int16_t gh = 46;
        g.drawRect(x, y, bw, gh, theme::kSeparator);
        if (histN_ > 1) {
            const int plotW = bw - 2;
            const int start = (histHead_ - histN_ + kHist) % kHist;
            for (int i = 0; i < histN_ && i < plotW; ++i) {
                const int idx = (start + histN_ - 1 - i + kHist) % kHist;  // newest at the right
                int v = hist_[idx] + 130;      // -130..-40 -> 0..90
                if (v < 0) v = 0;
                if (v > 90) v = 90;
                const int16_t h = static_cast<int16_t>(v * (gh - 2) / 90);
                const int16_t cx = static_cast<int16_t>(x + bw - 2 - i);
                if (h > 0)
                    g.fillRect(cx, static_cast<int16_t>(y + gh - 1 - h), 1, h, theme::kAccent);
            }
        }

        // Packets demodulated (bonus, at SF7/BW125) + last packet.
        y = static_cast<int16_t>(y + gh + 8);
        g.setFont(theme::kFontBold);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (haveData && s.packets > 0) {
            g.setTextColor(theme::kAccent);
            snprintf(buf, sizeof(buf), "%lu LoRa frame%s", static_cast<unsigned long>(s.packets),
                     s.packets == 1 ? "" : "s");
            g.drawString(buf, x, y);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "last %d dBm,  SNR %d dB", s.lastPktRssi, s.lastPktSnr);
            g.drawString(buf, x, static_cast<int16_t>(y + 20));
        } else {
            g.setTextColor(theme::kTextDim);
            g.drawString("No LoRa frames (SF7/BW125)", x, y);
            g.setFont(theme::kFontSmall);
            draw::wrapped(g, "The bar shows any RF energy; frames need the matching spreading factor.", x,
                          static_cast<int16_t>(y + 20), bw, 16);
        }

        // Footer: one Freq button cycling the presets.
        const Rect fb = freqBtn(a);
        draw::button(g, fb, "Freq", true);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (freqBtn(a).contains(tx, ty)) {
            cycleFreq();
            return true;
        }
        return false;
    }

    bool buttons(uint8_t fired) override {
        if (fired & hal::BtnOk) {  // OK cycles the frequency (button-only use)
            cycleFreq();
            return true;
        }
        return false;
    }

private:
    void cycleFreq() {
        freqIdx_ = (freqIdx_ + 1) % kFreqCount;
        histN_ = 0;
        histHead_ = 0;
        c5::loraMonStart(kFreqPresets[freqIdx_]);
        lastStartMs_ = millis();
    }

    static Rect freqBtn(const Rect& a) {
        const int16_t m = 10, bh = 40;
        const int16_t bwid = static_cast<int16_t>(a.w - 2 * m);
        return {static_cast<int16_t>(a.x + m), static_cast<int16_t>(a.y + a.h - 6 - bh), bwid, bh};
    }

    static constexpr int kHist = 240;  // recent RSSI samples for the sparkline (>= the plot width in px,
                                       // so the trace fills across to the left edge instead of stopping mid-screen)
    int8_t hist_[kHist];
    int histN_ = 0;
    int histHead_ = 0;
    uint32_t shownMs_ = 0;
    uint32_t lastStartMs_ = 0;
    int freqIdx_ = 1;  // start on 868.3 MHz
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraMonitorScreen;
MANTIS_SCREEN(LoraMonitorScreen)

#endif  // MANTIS_HAS_DISPLAY
