// Mantis - screen "Logger": log LoRa activity with the GPS position to a CSV on the SD card (the loralog
// tool) - the wardriving model applied to the 868 MHz band. The SX1262 is on the C5, driven over the link.
// While the screen is open the receive runs, so the levels show before logging starts; Start opens a new
// file in /mantis/lora and writes an activity row every 2 s (and, on a fixed SF, a row per packet with
// its whole payload); Stop, or leaving the screen, saves it. While it logs the settings are locked and
// the device does not stand by. Third of the LoRa tools (see docs/tools/lora.md). Receive only.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/gps/gps.h"
#include "tools/gps/zones.h"
#include "tools/link/link.h"  // c5::lora* - the SX1262 is on the C5
#include "tools/loralog/loralog.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/zones_panel.h"

namespace mantis::ui {

namespace {

// Same presets as the Monitor and the Sniffer, so a frequency found there is one tap away here.
constexpr uint32_t kFreqPresets[] = {868100000u, 868300000u, 868500000u, 869525000u, 915000000u, 433000000u};
constexpr int kFreqCount = static_cast<int>(sizeof(kFreqPresets) / sizeof(kFreqPresets[0]));
constexpr uint8_t kSfOpts[] = {0, 7, 8, 9, 10, 11, 12};  // 0 = Auto: sweep the SFs, log which are in use
constexpr int kSfCount = static_cast<int>(sizeof(kSfOpts) / sizeof(kSfOpts[0]));
struct SyncOpt { uint8_t sync; const char* name; };
constexpr SyncOpt kSyncOpts[] = {{0x12, "0x12 priv"}, {0x34, "0x34 pub"}, {0x2B, "0x2B mesh"}};
constexpr int kSyncCount = static_cast<int>(sizeof(kSyncOpts) / sizeof(kSyncOpts[0]));
constexpr uint8_t kBw125 = 0x04;

// "7 9" for the SFs set in a mask (bit i = SF 7 + i), "-" for none.
void sfList(uint16_t mask, char* out, size_t n) {
    size_t k = 0;
    out[0] = '\0';
    for (int i = 0; i < 6 && k + 4 < n; ++i)
        if (mask & (1u << i)) k += static_cast<size_t>(snprintf(out + k, n - k, k ? " %d" : "%d", 7 + i));
    if (k == 0) snprintf(out, n, "-");
}

class LoraLoggerScreen : public Screen {
public:
    const char* title() const override { return "Logger"; }
    const char* subtitle() const override { return "Log activity with GPS"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora | hal::CapSdCard; }
    uint16_t order() const override { return 153; }

    void enter() override {
        message_[0] = '\0';
        zones_.close();
        start();
    }

    // Back closes the zones panel first, its keyboard before it (the receive, and the log, go on behind it).
    bool back() override { return zones_.back(); }
    bool subView() const override { return zones_.isOpen(); }
    bool buttons(uint8_t fired) override { return zones_.buttons(fired); }

    // Leaving saves the log and stops the receive. The wired Ethernet stays down (its W5500 disturbs
    // the GPS): a wired tool brings it up when it needs it.
    void leave() override {
        loralog::stop();
        c5::loraStop();
    }

    bool update() override {
        const uint32_t now = millis();
        bool redraw = false;
        if (message_[0] != '\0' && now - messageAt_ > 3000) {
            message_[0] = '\0';
            redraw = true;
        }
        if (c5::loraStatusMs() != statusMs_ || c5::loraPktMs() != pktMs_) {
            statusMs_ = c5::loraStatusMs();
            pktMs_ = c5::loraPktMs();
            redraw = true;
        }
        if (now - lastDrawMs_ >= 1000) {  // the clock, the row counts and the GPS state move on their own
            lastDrawMs_ = now;
            redraw = true;
        }
        // Re-arm if the receive never answered or stalled (the C5 still booting, or rebooted by a
        // stand-by wake, or the bus taken by the Ethernet), as the Monitor and the Sniffer do.
        if (c5::available() && now - lastStartMs_ > 2500 &&
            (c5::loraStatusMs() == 0 || now - c5::loraStatusMs() > 2500)) {
            start();
            redraw = true;
        }
        return redraw && !zones_.typing();  // the zone keyboard redraws on its own keys
    }

    void draw(Gfx& g, const Rect& a) override {
        if (zones_.isOpen()) {
            zones_.draw(g, a);
            return;
        }
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 2 * (x - a.x));
        const bool logging = loralog::running();
        const link::LoraStatus& s = c5::loraStatus();
        const bool fresh = c5::loraStatusMs() != 0 && millis() - c5::loraStatusMs() < 3000;
        const bool haveRssi = fresh && s.present && s.rssiNow < 0;  // 0 = receive just started, no reading
        char buf[64];

        // Header: label, frequency, and REC with the time logged (or "ready").
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        g.drawString("LOGGER", x, static_cast<int16_t>(a.y + 6));
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        snprintf(buf, sizeof(buf), "%.3f MHz", kFreqPresets[freqIdx_] / 1000000.0);
        g.drawString(buf, x, static_cast<int16_t>(a.y + 22));
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        const int16_t rrx = static_cast<int16_t>(a.x + a.w - 12);
        if (logging) {
            const uint32_t t = loralog::elapsedS();
            g.setTextColor(theme::kError);
            snprintf(buf, sizeof(buf), "REC %lu:%02lu", static_cast<unsigned long>(t / 60),
                     static_cast<unsigned long>(t % 60));
        } else {
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "ready");
        }
        g.drawString(buf, rrx, static_cast<int16_t>(a.y + 8));
        // Small level bar (-130..-30 dBm) under the state.
        int16_t y = static_cast<int16_t>(a.y + 26);
        g.drawRoundRect(rrx - 90, y, 90, 7, 2, theme::kSeparator);
        if (haveRssi) {
            int pct = s.rssiNow + 130;
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            const int16_t fill = static_cast<int16_t>((90 - 4) * pct / 100);
            if (fill > 0)
                g.fillRoundRect(static_cast<int16_t>(rrx - 88), static_cast<int16_t>(y + 2), fill, 3, 1, theme::kAccent);
        }

        // Settings line, or a message for a moment after Start / Stop.
        y = static_cast<int16_t>(a.y + 46);
        g.drawFastHLine(x, y, bw, theme::kSeparator);
        y = static_cast<int16_t>(y + 5);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (message_[0] != '\0') {
            g.setTextColor(theme::kAccent);
            draw::fitted(g, message_, x, y, bw);
        } else {
            g.setTextColor(theme::kTextDim);
            if (kSfOpts[sfIdx_] == 0)
                snprintf(buf, sizeof(buf), "SF Auto  BW125  sync %s", kSyncOpts[syncIdx_].name);
            else
                snprintf(buf, sizeof(buf), "SF%u  BW125  sync %s", kSfOpts[sfIdx_], kSyncOpts[syncIdx_].name);
            draw::fitted(g, buf, x, y, bw);
        }

        // Levels.
        y = static_cast<int16_t>(y + 20);
        g.setTextColor(theme::kText);
        if (haveRssi)
            snprintf(buf, sizeof(buf), "RSSI %d  floor %d  busy %u%%", s.rssiNow, s.rssiFloor, s.busyPct);
        else
            strlcpy(buf, fresh && !s.present ? "Radio not answering" : "Starting the receive...", sizeof(buf));
        draw::fitted(g, buf, x, y, bw);

        // What the receive finds: the SFs in use (Auto), or the packets (fixed SF).
        y = static_cast<int16_t>(y + 18);
        if (kSfOpts[sfIdx_] == 0) {
            char inUse[24], readable[24];
            sfList(fresh ? s.seenMask : 0, inUse, sizeof(inUse));
            sfList(fresh ? s.decodedMask : 0, readable, sizeof(readable));
            snprintf(buf, sizeof(buf), "SF in use: %s   readable: %s", inUse, readable);
        } else if (c5::loraRecentCount() > 0) {
            snprintf(buf, sizeof(buf), "Packets: %lu   last %d dBm", static_cast<unsigned long>(c5::loraPktCount()),
                     c5::loraRecent(0).rssi);
        } else {
            snprintf(buf, sizeof(buf), "Packets: 0");
        }
        draw::fitted(g, buf, x, y, bw);

        // GPS: whether the rows get a position (short enough to fit the width, so nothing is cut).
        y = static_cast<int16_t>(y + 22);
        const nmea::Fix& f = gps::fix();
        if (!gps::begun()) {
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "No GPS: no position");
        } else if (!gps::receiving()) {
            g.setTextColor(theme::kWarning);
            snprintf(buf, sizeof(buf), "GPS silent: no position");
        } else if (!f.valid) {
            g.setTextColor(theme::kWarning);
            snprintf(buf, sizeof(buf), "GPS searching: no position");
        } else if (zones::inside(f.lat, f.lon) >= 0) {
            g.setTextColor(theme::kWarning);
            snprintf(buf, sizeof(buf), "Exclusion zone: no position");
        } else {
            g.setTextColor(theme::kAccent);
            snprintf(buf, sizeof(buf), "GPS fix, %u satellites", f.satellites);
        }
        draw::fitted(g, buf, x, y, bw);

        // The exclusion zones, a row that opens them (as the Zones button of the GPS screen does).
        y = static_cast<int16_t>(y + 22);
        g.setTextColor(theme::kTextDim);
        g.drawString("Exclusion zones", x, y);
        if (zones::count() > 0) snprintf(buf, sizeof(buf), "%d set  >", zones::count());
        else strlcpy(buf, "none  >", sizeof(buf));
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(buf, rrx, y);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::addControl(zonesRow(a));

        // The log itself.
        y = static_cast<int16_t>(y + 22);
        g.drawFastHLine(x, y, bw, theme::kSeparator);
        y = static_cast<int16_t>(y + 6);
        if (logging) {  // the file being written, by name and place, to find it on the card afterwards
            g.setTextColor(theme::kText);
            snprintf(buf, sizeof(buf), "Rows: %lu activity, %lu packets",
                     static_cast<unsigned long>(loralog::activityRows()),
                     static_cast<unsigned long>(loralog::packetRows()));
            draw::fitted(g, buf, x, y, bw);
            snprintf(buf, sizeof(buf), "File: %s", fileName(loralog::path()));
            draw::fitted(g, buf, x, static_cast<int16_t>(y + 20), bw);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, "in /mantis/lora on the SD card", x, static_cast<int16_t>(y + 38), bw);
        } else {
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "Start writes a CSV to /mantis/lora on the SD card. Stop or leaving saves it.", x, y,
                          bw, 16);
        }

        // Footer: Freq, SF, Sync (locked while logging), Start / Stop.
        const Btns bt = btns(a);
        draw::button(g, bt.freq, "Freq", !logging);
        if (kSfOpts[sfIdx_] == 0) strlcpy(buf, "Auto", sizeof(buf));
        else snprintf(buf, sizeof(buf), "SF%u", kSfOpts[sfIdx_]);
        draw::button(g, bt.sf, buf, !logging);
        snprintf(buf, sizeof(buf), "Sy%02X", kSyncOpts[syncIdx_].sync);
        draw::button(g, bt.sync, buf, !logging);
        draw::button(g, bt.rec, logging ? "Stop" : "Start", true);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (zones_.isOpen()) return zones_.tap(tx, ty, a);
        if (zonesRow(a).contains(tx, ty)) {  // also while logging: a zone counts from the next row
            zones_.open();
            return true;
        }
        const Btns bt = btns(a);
        if (bt.rec.contains(tx, ty)) {
            toggle();
            return true;
        }
        if (loralog::running()) return false;  // the settings are locked while logging
        if (bt.freq.contains(tx, ty)) {
            freqIdx_ = (freqIdx_ + 1) % kFreqCount;
            start();
            return true;
        }
        if (bt.sf.contains(tx, ty)) {
            sfIdx_ = (sfIdx_ + 1) % kSfCount;
            start();
            return true;
        }
        if (bt.sync.contains(tx, ty)) {
            syncIdx_ = (syncIdx_ + 1) % kSyncCount;
            start();
            return true;
        }
        return false;
    }

private:
    void start() {
        c5::loraStart(kFreqPresets[freqIdx_], kSfOpts[sfIdx_], kBw125, kSyncOpts[syncIdx_].sync);
        lastStartMs_ = millis();
    }

    void toggle() {
        if (loralog::running()) {
            loralog::stop();
            snprintf(message_, sizeof(message_), "Saved %s", fileName(loralog::path()));
        } else if (loralog::start(kFreqPresets[freqIdx_], kSfOpts[sfIdx_], kSyncOpts[syncIdx_].sync)) {
            // The file name is shown whole below, with its folder; here it would not fit the line.
            snprintf(message_, sizeof(message_), "Logging started");
        } else {
            snprintf(message_, sizeof(message_), "No SD card");
        }
        messageAt_ = millis();
    }

    static const char* fileName(const char* path) {
        const char* s = strrchr(path, '/');
        return s ? s + 1 : path;
    }

    // The "Exclusion zones" row, which opens them (its y follows draw()).
    static Rect zonesRow(const Rect& a) {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 130), static_cast<int16_t>(a.w - 16), 22};
    }

    struct Btns { Rect freq, sf, sync, rec; };
    static Btns btns(const Rect& a) {
        Btns b;
        const int16_t m = 8, gap = 6, bh = 40;
        const int16_t bwid = static_cast<int16_t>((a.w - 2 * m - 3 * gap) / 4);
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        b.freq = {static_cast<int16_t>(a.x + m), y, bwid, bh};
        b.sf = {static_cast<int16_t>(a.x + m + (bwid + gap)), y, bwid, bh};
        b.sync = {static_cast<int16_t>(a.x + m + 2 * (bwid + gap)), y, bwid, bh};
        b.rec = {static_cast<int16_t>(a.x + m + 3 * (bwid + gap)), y, bwid, bh};
        return b;
    }

    ZonesPanel zones_;
    uint32_t statusMs_ = 0;
    uint32_t pktMs_ = 0;
    uint32_t lastStartMs_ = 0;
    uint32_t lastDrawMs_ = 0;
    uint32_t messageAt_ = 0;
    char message_[48] = "";
    int freqIdx_ = 3;  // 869.525 MHz, as the Sniffer
    int sfIdx_ = 0;    // Auto
    int syncIdx_ = 0;  // 0x12
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraLoggerScreen;
MANTIS_SCREEN(LoraLoggerScreen)

#endif  // MANTIS_HAS_DISPLAY
