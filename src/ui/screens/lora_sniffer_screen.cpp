// Mantis - screen "Sniffer": capture raw LoRa packets on the SX1262 (on the C5, driven over the link)
// and list them. Tune to the target's frequency, spreading factor / bandwidth and sync word; each
// demodulated packet shows its RSSI, SNR, length and the first payload bytes. Receive only. Second of
// the LoRa tools (see docs/tools/lora.md). Responsible use: capture only traffic you are allowed to.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/link/link.h"  // c5::loraSniff* - the SX1262 is on the C5
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

// Frequencies the Freq button cycles; default 869.525 (the common EU868 / Meshtastic channel).
constexpr uint32_t kFreqPresets[] = {868100000u, 868300000u, 868500000u, 869525000u, 915000000u, 433000000u};
constexpr int kFreqCount = static_cast<int>(sizeof(kFreqPresets) / sizeof(kFreqPresets[0]));

// Sync words the Sync button cycles: 0x12 private / open, 0x34 public (LoRaWAN), 0x2B Meshtastic.
struct SyncOpt { uint8_t sync; const char* name; };
constexpr SyncOpt kSyncOpts[] = {{0x12, "0x12 priv"}, {0x34, "0x34 pub"}, {0x2B, "0x2B mesh"}};
constexpr int kSyncCount = static_cast<int>(sizeof(kSyncOpts) / sizeof(kSyncOpts[0]));

constexpr uint8_t kBw125 = 0x04;  // SX126x LoRa bandwidth code for 125 kHz
constexpr uint8_t kSf = 7;

class LoraSnifferScreen : public Screen {
public:
    const char* title() const override { return "Sniffer"; }
    const char* subtitle() const override { return "Capture LoRa packets"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 151; }  // right after the Monitor, under the LoRa section

    void enter() override {
        shownMs_ = 0;
        start();
    }

    // The SX1262 and the W5500 share the one SPI bus on the C5. Sniffing takes it from the wired
    // Ethernet, so stop and bring the Ethernet back up on the way out (the LAN icon returns).
    void leave() override {
        c5::loraSniffStop();
        c5::ethUp();
    }

    bool update() override {
        if (c5::loraSniffMs() != shownMs_) {  // a new packet arrived
            shownMs_ = c5::loraSniffMs();
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 2 * (x - a.x));
        char buf[48];

        // Header: SNIFFER label + frequency (big), with SF/BW and the packet count on the right.
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        g.drawString("SNIFFER", x, static_cast<int16_t>(a.y + 6));
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        snprintf(buf, sizeof(buf), "%.3f MHz", kFreqPresets[freqIdx_] / 1000000.0);
        g.drawString(buf, x, static_cast<int16_t>(a.y + 22));

        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        const int16_t rrx = static_cast<int16_t>(a.x + a.w - 12);
        g.setTextColor(theme::kTextDim);
        snprintf(buf, sizeof(buf), "SF%u  BW125", kSf);
        g.drawString(buf, rrx, static_cast<int16_t>(a.y + 8));
        g.setTextColor(theme::kAccent);
        snprintf(buf, sizeof(buf), "%lu pkt", static_cast<unsigned long>(c5::loraSniffCount()));
        g.drawString(buf, rrx, static_cast<int16_t>(a.y + 26));

        // Sync-word line.
        int16_t y = static_cast<int16_t>(a.y + 48);
        g.drawFastHLine(x, y, bw, theme::kSeparator);
        y = static_cast<int16_t>(y + 7);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        snprintf(buf, sizeof(buf), "sync %s", kSyncOpts[syncIdx_].name);
        g.drawString(buf, x, y);
        y = static_cast<int16_t>(y + 18);

        // Recent packets, newest first - one compact line each, green if the CRC checks out.
        const int n = c5::loraSniffRecentCount();
        if (n == 0) {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kWarning);
            g.drawString("Listening...", x, static_cast<int16_t>(y + 4));
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "No packets yet. Set the frequency and sync word to match the target.", x,
                          static_cast<int16_t>(y + 26), bw, 16);
        } else {
            const int rows = n < 5 ? n : 5;
            for (int i = 0; i < rows; ++i) {
                const auto& p = c5::loraSniffRecent(i);
                g.setTextColor(p.crcOk ? theme::kAccent : theme::kError);
                int k = snprintf(buf, sizeof(buf), "%d dBm %uB ", p.rssi, static_cast<unsigned>(p.len));
                for (uint8_t b = 0; b < p.len && b < 6 && k < static_cast<int>(sizeof(buf)) - 4; ++b)
                    k += snprintf(buf + k, sizeof(buf) - static_cast<size_t>(k), "%02X", p.data[b]);
                if (p.len > 6 && k < static_cast<int>(sizeof(buf)) - 3)
                    snprintf(buf + k, sizeof(buf) - static_cast<size_t>(k), "..");
                g.drawString(buf, x, y);
                y = static_cast<int16_t>(y + 18);
            }
        }

        // Footer: Freq and Sync buttons.
        const Btns bt = btns(a);
        draw::button(g, bt.freq, "Freq", true);
        draw::button(g, bt.sync, "Sync", true);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        const Btns bt = btns(a);
        if (bt.freq.contains(tx, ty)) { freqIdx_ = (freqIdx_ + 1) % kFreqCount; start(); return true; }
        if (bt.sync.contains(tx, ty)) { syncIdx_ = (syncIdx_ + 1) % kSyncCount; start(); return true; }
        return false;
    }

    bool buttons(uint8_t fired) override {
        if (fired & hal::BtnOk) { freqIdx_ = (freqIdx_ + 1) % kFreqCount; start(); return true; }
        return false;
    }

private:
    void start() {
        c5::loraSniffStart(kFreqPresets[freqIdx_], kSf, kBw125, kSyncOpts[syncIdx_].sync);
    }

    struct Btns { Rect freq, sync; };
    static Btns btns(const Rect& a) {
        Btns b;
        const int16_t m = 10, gap = 8, bh = 40;
        const int16_t bwid = static_cast<int16_t>((a.w - 2 * m - gap) / 2);
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        b.freq = {static_cast<int16_t>(a.x + m), y, bwid, bh};
        b.sync = {static_cast<int16_t>(a.x + m + bwid + gap), y, bwid, bh};
        return b;
    }

    uint32_t shownMs_ = 0;
    int freqIdx_ = 3;  // 869.525 MHz
    int syncIdx_ = 0;  // 0x12
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraSnifferScreen;
MANTIS_SCREEN(LoraSnifferScreen)

#endif  // MANTIS_HAS_DISPLAY
