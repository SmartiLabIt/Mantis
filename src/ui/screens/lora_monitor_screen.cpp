// Mantis - screen "Monitor": survey a LoRa frequency on the SX1262 (on the C5, driven over the link).
// Shows the live RSSI of the chosen frequency, a rolling noise floor / peak, a channel-busy percentage
// and a recent-activity sparkline (the energy - is this channel alive?), and sweeps the spreading
// factors to show where a signal is present (SF 7-12, marked decoded / signal / none) so you can find an
// unknown transmission's SF without its network code. Receive only, no save - this is the "look around"
// tool; once you have the frequency and SF, open the Sniffer to read and record the packets. The
// frequency is selectable (EU 868, US 915, 433...), and the Waterfall opens it on the frequency of a
// signal it shows. First of the LoRa tools (see docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/link/link.h"  // c5::lora* - the SX1262 is on the C5
#include "ui/draw.h"
#include "ui/lora_tune.h"  // the frequency the Waterfall hands over
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

// Frequencies (Hz) the Freq button cycles. The EU868 band first (868.1/868.3/868.5 and the common
// Meshtastic default 869.525), then 915 (US/AU ISM) and 433 for a look at the lower band.
constexpr uint32_t kFreqPresets[] = {868100000u, 868300000u, 868500000u, 869525000u, 915000000u, 433000000u};
constexpr int kFreqCount = static_cast<int>(sizeof(kFreqPresets) / sizeof(kFreqPresets[0]));

constexpr uint8_t kBw125 = 0x04;  // SX126x LoRa bandwidth code for 125 kHz
constexpr uint8_t kSyncScan = 0x12;  // decode attempt during the sweep uses the standard private sync

class LoraMonitorScreen : public Screen {
public:
    const char* title() const override { return "Monitor"; }
    const char* subtitle() const override { return "Activity + find the SF"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    // The LoRa section sits after Sub-GHz (140-142), before Storage (160): the menu orders Modules by this
    // number across its sections, so the LoRa screens keep to 145-159.
    uint16_t order() const override { return 145; }

    void enter() override {
        histN_ = 0;
        histHead_ = 0;
        shownMs_ = 0;
        loratune::Tune t;
        if (loratune::take(t)) customHz_ = t.freqHz;  // opened by the Waterfall: its frequency
        start();
        lastStartMs_ = millis();
    }

    // The SX1262 and the W5500 share the one SPI bus on the C5: stop the survey on the way out. The
    // wired Ethernet stays down (its W5500 disturbs the GPS); a wired tool brings it up when needed.
    void leave() override { c5::loraStop(); }

    bool update() override {
        const uint32_t now = millis();
        bool redraw = false;
        const uint32_t ms = c5::loraStatusMs();
        if (ms != shownMs_) {
            shownMs_ = ms;
            const link::LoraStatus& s = c5::loraStatus();
            if (s.running && s.rssiNow < 0) {  // 0 = no reading yet: plotting it drew a false full-height spike
                hist_[histHead_] = s.rssiNow;
                histHead_ = (histHead_ + 1) % kHist;
                if (histN_ < kHist) ++histN_;
            }
            redraw = true;
        }
        // Re-arm if the survey never answered or the stream stalled (e.g. the C5 took the bus back).
        if (c5::available() && now - lastStartMs_ > 2500 && (shownMs_ == 0 || now - shownMs_ > 2500)) {
            start();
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
        const bool haveRssi = haveData && s.present && s.rssiNow < 0;  // 0 = receive just started, no reading
        char buf[56];

        // Band label + big frequency.
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        g.drawString("FREQUENCY", x, static_cast<int16_t>(a.y + 6));
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        const uint32_t fhz = haveData ? s.freqHz : freqHz();
        snprintf(buf, sizeof(buf), "%.3f MHz", fhz / 1000000.0);
        g.drawString(buf, x, static_cast<int16_t>(a.y + 22));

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
        } else if (haveRssi) {
            g.setTextColor(theme::kText);
            snprintf(buf, sizeof(buf), "%d dBm", s.rssiNow);
            g.drawString(buf, rrx, static_cast<int16_t>(a.y + 24));
        }

        // Live RSSI bar (-130..-30 dBm), with the current level filled.
        int16_t y = static_cast<int16_t>(a.y + 48);
        g.drawRoundRect(x, y, bw, 10, 3, theme::kSeparator);
        if (haveRssi) {
            int pct = s.rssiNow + 130;  // -130..-30 dBm -> 0..100
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            const int16_t fill = static_cast<int16_t>((bw - 4) * pct / 100);
            if (fill > 0)
                g.fillRoundRect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), fill, 6, 2,
                                theme::kAccent);
        }

        // Floor / peak / busy line.
        y = static_cast<int16_t>(y + 16);
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        if (haveRssi) {
            snprintf(buf, sizeof(buf), "floor %d peak %d busy %u%%", s.rssiFloor, s.rssiPeak, s.busyPct);
            g.drawString(buf, x, y);
        } else {
            g.drawString(haveData && !s.present ? "radio not answering" : "starting...", x, y);
        }

        // Activity sparkline: the recent RSSI history scaled so a quiet channel stays flat.
        y = static_cast<int16_t>(y + 16);
        const int16_t gh = 38;
        g.drawRect(x, y, bw, gh, theme::kSeparator);
        if (histN_ > 1) {
            const int plotW = bw - 2;
            const int start = (histHead_ - histN_ + kHist) % kHist;
            for (int i = 0; i < histN_ && i < plotW; ++i) {
                const int idx = (start + histN_ - 1 - i + kHist) % kHist;  // newest at the right
                int v = hist_[idx] + 110;      // noise floor (~-110) -> 0, a strong signal (-40) -> 70,
                if (v < 0) v = 0;              // so a quiet channel stays flat and only real activity rises
                if (v > 70) v = 70;
                const int16_t h = static_cast<int16_t>(v * (gh - 2) / 70);
                const int16_t cx = static_cast<int16_t>(x + bw - 2 - i);
                if (h > 0) g.fillRect(cx, static_cast<int16_t>(y + gh - 1 - h), 1, h, theme::kAccent);
            }
        }

        // SF discovery: one cell per spreading factor (7..12), coloured by what the sweep found there -
        // green = decoded (readable), amber = signal present but not decoded, dim = nothing. The cell
        // being swept right now is outlined. This is how you find an unknown transmission's SF.
        y = static_cast<int16_t>(y + gh + 6);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Signals (SF)", x, y);
        y = static_cast<int16_t>(y + 15);
        const int cells = 6;  // SF7..SF12
        const int16_t cgap = 5;
        const int16_t cw = static_cast<int16_t>((bw - (cells - 1) * cgap) / cells);
        const int16_t ch = 24;
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        for (int i = 0; i < cells; ++i) {
            const int16_t cx = static_cast<int16_t>(x + i * (cw + cgap));
            const bool seen = haveData && (s.seenMask & (1u << i));
            const bool dec = haveData && (s.decodedMask & (1u << i));
            const uint16_t col = dec ? theme::kAccent : (seen ? theme::kWarning : theme::kSeparator);
            if (dec || seen)
                g.fillRoundRect(cx, y, cw, ch, 3, col);
            else
                g.drawRoundRect(cx, y, cw, ch, 3, col);
            g.setTextColor((dec || seen) ? theme::kBackground : theme::kTextDim);
            snprintf(buf, sizeof(buf), "%d", 7 + i);
            g.drawString(buf, static_cast<int16_t>(cx + cw / 2), static_cast<int16_t>(y + ch / 2));
        }
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        if (haveData && s.decodedMask)
            g.drawString("green = readable -> open Sniffer on that SF", x, static_cast<int16_t>(y + ch + 5));
        else if (haveData && s.seenMask)
            g.drawString("amber = signal, code unknown", x, static_cast<int16_t>(y + ch + 5));
        else
            g.drawString("sweeping the spreading factors...", x, static_cast<int16_t>(y + ch + 5));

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
    uint32_t freqHz() const { return customHz_ ? customHz_ : kFreqPresets[freqIdx_]; }
    void start() { c5::loraStart(freqHz(), 0 /*Auto: sweep the SFs*/, kBw125, kSyncScan); }

    void cycleFreq() {  // from a frequency the Waterfall handed over, the first press returns to the presets
        if (customHz_ == 0) freqIdx_ = (freqIdx_ + 1) % kFreqCount;
        customHz_ = 0;
        histN_ = 0;
        histHead_ = 0;
        start();
        lastStartMs_ = millis();
    }

    static Rect freqBtn(const Rect& a) {
        const int16_t m = 10, bh = 40;
        const int16_t bwid = static_cast<int16_t>(a.w - 2 * m);
        return {static_cast<int16_t>(a.x + m), static_cast<int16_t>(a.y + a.h - 6 - bh), bwid, bh};
    }

    static constexpr int kHist = 240;  // recent RSSI samples for the sparkline (>= the plot width in px)
    int8_t hist_[kHist];
    int histN_ = 0;
    int histHead_ = 0;
    uint32_t shownMs_ = 0;
    uint32_t lastStartMs_ = 0;
    int freqIdx_ = 1;  // start on 868.3 MHz
    uint32_t customHz_ = 0;  // a frequency from the Waterfall (0 = the preset)
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraMonitorScreen;
MANTIS_SCREEN(LoraMonitorScreen)

#endif  // MANTIS_HAS_DISPLAY
