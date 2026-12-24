// Mantis - screen "Sniffer": capture raw LoRa packets on the SX1262 (on the C5, driven over the link).
// Locked on one frequency + spreading factor + sync word (set them to the target, or to what the Monitor
// found; the Scanner opens it on what it found there, bandwidth included), it shows a live list of the
// recent packets (RSSI, SNR, length, first bytes, green when the CRC checks out) and a thin activity bar;
// tap a packet to see its full payload; Rec records every packet, full payload, to /mantis/lora/<label>.txt
// on the SD card (the label names the file so captures stay sorted). Receive only. Second of the LoRa tools
// (see docs/tools/lora.md) - the "read and record" one.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cctype>
#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/link/link.h"  // c5::lora* - the SX1262 is on the C5
#include "ui/draw.h"
#include "ui/keyboard.h"
#include "ui/lora_tune.h"  // the settings the Scanner hands over
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kFreqPresets[] = {868100000u, 868300000u, 868500000u, 869525000u, 915000000u, 433000000u};
constexpr int kFreqCount = static_cast<int>(sizeof(kFreqPresets) / sizeof(kFreqPresets[0]));

constexpr uint8_t kSfs[] = {7, 8, 9, 10, 11, 12};
constexpr int kSfCount = static_cast<int>(sizeof(kSfs) / sizeof(kSfs[0]));

struct SyncOpt { uint8_t sync; const char* name; };
constexpr SyncOpt kSyncOpts[] = {{0x12, "0x12 priv"}, {0x34, "0x34 pub"}, {0x2B, "0x2B mesh"}};
constexpr int kSyncCount = static_cast<int>(sizeof(kSyncOpts) / sizeof(kSyncOpts[0]));

constexpr uint8_t kBw125 = 0x04;

const char* bwName(uint8_t code) {  // the SX126x bandwidth codes the Scanner hands over
    switch (code) {
    case 0x03: return "BW62.5";
    case 0x05: return "BW250";
    case 0x06: return "BW500";
    default: return "BW125";
    }
}

// "/mantis/lora/<safe label>.txt" (keeps alnum, dash, underscore; spaces -> underscore).
void pathForLabel(const char* label, char* out, size_t sz) {
    char safe[28];
    int k = 0;
    for (const char* p = label; *p != '\0' && k < static_cast<int>(sizeof(safe)) - 1; ++p) {
        const char c = *p;
        if (isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') safe[k++] = c;
        else if (c == ' ') safe[k++] = '_';
    }
    safe[k] = '\0';
    if (k == 0) strcpy(safe, "capture");
    snprintf(out, sz, "/mantis/lora/%s.txt", safe);
}

class LoraSnifferScreen : public Screen {
public:
    const char* title() const override { return "Sniffer"; }
    const char* subtitle() const override { return "Capture + record packets"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 146; }

    void enter() override {
        shownMs_ = 0;
        detail_ = false;
        naming_ = false;
        message_[0] = '\0';
        loratune::Tune t;
        if (loratune::take(t)) {  // opened by the Scanner: its frequency, bandwidth, SF and sync
            customHz_ = t.freqHz;
            bw_ = t.bw;
            for (int i = 0; i < kSfCount; ++i)
                if (kSfs[i] == t.sf) sfIdx_ = i;
            for (int i = 0; i < kSyncCount; ++i)
                if (kSyncOpts[i].sync == t.sync) syncIdx_ = i;
        }
        start();
    }

    void leave() override {
        c5::loraLogStop();
        c5::loraStop();
    }

    bool update() override {
        if (naming_ || detail_) return false;  // frozen while typing a label or inspecting a packet
        const uint32_t now = millis();
        bool redraw = false;
        if (message_[0] != '\0' && now - messageAt_ > 2500) { message_[0] = '\0'; redraw = true; }
        if (c5::loraPktMs() != shownMs_ || c5::loraStatusMs() != statusMs_) {
            shownMs_ = c5::loraPktMs();
            statusMs_ = c5::loraStatusMs();
            redraw = true;
        }
        // Re-arm if the receive never answered or the stream stalled - e.g. the start command was missed
        // because the C5 was still booting, or the bus arbiter handed the radio to the Ethernet. Without
        // this the screen would sit on "Listening..." forever (the Monitor already does the same).
        if (c5::available() && now - lastStartMs_ > 2500 &&
            (c5::loraStatusMs() == 0 || now - c5::loraStatusMs() > 2500)) {
            start();
            redraw = true;
        }
        return redraw;
    }

    void draw(Gfx& g, const Rect& a) override {
        if (naming_) { kb_.draw(g, a); return; }
        if (detail_) { drawDetail(g, a); return; }

        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 2 * (x - a.x));
        char buf[48];
        const bool logging = c5::loraLogging();

        // Header: label, frequency, and the packet count (or REC + logged count).
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        g.drawString("SNIFFER", x, static_cast<int16_t>(a.y + 6));
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        snprintf(buf, sizeof(buf), "%.3f MHz", freqHz() / 1000000.0);
        g.drawString(buf, x, static_cast<int16_t>(a.y + 22));

        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        const int16_t rrx = static_cast<int16_t>(a.x + a.w - 12);
        if (logging) {
            g.setTextColor(theme::kError);
            snprintf(buf, sizeof(buf), "REC %lu", static_cast<unsigned long>(c5::loraLogCount()));
        } else {
            g.setTextColor(theme::kAccent);
            snprintf(buf, sizeof(buf), "%lu pkt", static_cast<unsigned long>(c5::loraPktCount()));
        }
        g.drawString(buf, rrx, static_cast<int16_t>(a.y + 8));

        // Thin activity bar (energy) + config line: SF and sync in use, so you can see a signal is there
        // even before anything decodes, and confirm what you are tuned to.
        const link::LoraStatus& s = c5::loraStatus();
        const bool haveStatus = c5::loraStatusMs() != 0;
        int16_t y = static_cast<int16_t>(a.y + 26);
        g.drawRoundRect(rrx - 90, y, 90, 7, 2, theme::kSeparator);
        if (haveStatus && s.present && s.rssiNow < 0) {  // 0 = receive just started, no reading yet
            int pct = s.rssiNow + 130;
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            const int16_t fill = static_cast<int16_t>((90 - 4) * pct / 100);
            if (fill > 0)
                g.fillRoundRect(static_cast<int16_t>(rrx - 90 + 2), static_cast<int16_t>(y + 2), fill, 3, 1,
                                theme::kAccent);
        }

        y = static_cast<int16_t>(a.y + 46);
        g.drawFastHLine(x, y, bw, theme::kSeparator);
        y = static_cast<int16_t>(y + 5);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        // One line that must fit the width (it used to run off the edge): drawn with fitted(), which cuts it
        // with "..." if needed - a long capture label in the message included. The footer already shows SF
        // and sync, so once packets are listed the line becomes the hint.
        if (message_[0] != '\0') {
            g.setTextColor(theme::kAccent);
            draw::fitted(g, message_, x, y, bw);
        } else {
            g.setTextColor(theme::kTextDim);
            if (c5::loraRecentCount() > 0)
                snprintf(buf, sizeof(buf), "Tap a packet to open it");
            else
                snprintf(buf, sizeof(buf), "SF%u  %s  sync %s", kSfs[sfIdx_], bwName(bw_), kSyncOpts[syncIdx_].name);
            draw::fitted(g, buf, x, y, bw);
        }
        listY_ = static_cast<int16_t>(y + 17);

        // Recent packets, newest first - one compact line each, green if the CRC checks out, tappable.
        const int n = c5::loraRecentCount();
        if (n == 0) {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kWarning);
            g.drawString("Listening...", x, static_cast<int16_t>(listY_ + 4));
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "No packets here. Match SF and sync to the target (the Monitor finds the SF).",
                          x, static_cast<int16_t>(listY_ + 26), bw, 16);
        } else {
            g.setFont(theme::kFontSmall);
            const int rows = n < kRows ? n : kRows;
            int16_t ry = listY_;
            for (int i = 0; i < rows; ++i) {
                const auto& p = c5::loraRecent(i);
                g.setTextColor(p.crcOk ? theme::kAccent : theme::kError);
                int k = snprintf(buf, sizeof(buf), "%d dBm %uB ", p.rssi, static_cast<unsigned>(p.len));
                for (uint8_t b = 0; b < p.len && b < 6 && k < static_cast<int>(sizeof(buf)) - 4; ++b)
                    k += snprintf(buf + k, sizeof(buf) - static_cast<size_t>(k), "%02X", p.data[b]);
                if (p.len > 6 && k < static_cast<int>(sizeof(buf)) - 3)
                    snprintf(buf + k, sizeof(buf) - static_cast<size_t>(k), "..");
                g.drawString(buf, x, ry);
                ry = static_cast<int16_t>(ry + kRowH);
            }
        }

        // Footer: Freq, SF, Sync, Rec (Stop when logging). Four buttons across the width.
        const Btns bt = btns(a);
        draw::button(g, bt.freq, "Freq", true);
        snprintf(buf, sizeof(buf), "SF%u", kSfs[sfIdx_]);
        draw::button(g, bt.sf, buf, true);
        snprintf(buf, sizeof(buf), "Sy%02X", kSyncOpts[syncIdx_].sync);
        draw::button(g, bt.sync, buf, true);
        draw::button(g, bt.rec, logging ? "Stop" : "Rec", true);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (naming_) return tapNaming(tx, ty, a);
        if (detail_) { detail_ = false; return true; }  // any tap leaves the detail view
        const Btns bt = btns(a);
        if (bt.freq.contains(tx, ty)) {  // the presets again, at 125 kHz (a Scanner setting is left)
            if (customHz_ == 0) freqIdx_ = (freqIdx_ + 1) % kFreqCount;
            customHz_ = 0;
            bw_ = kBw125;
            start();
            return true;
        }
        if (bt.sf.contains(tx, ty)) { sfIdx_ = (sfIdx_ + 1) % kSfCount; start(); return true; }
        if (bt.sync.contains(tx, ty)) { syncIdx_ = (syncIdx_ + 1) % kSyncCount; start(); return true; }
        if (bt.rec.contains(tx, ty)) { toggleRec(); return true; }
        // A tap on a packet row opens its detail.
        const int n = c5::loraRecentCount();
        if (n > 0 && ty >= listY_) {
            const int row = (ty - listY_) / kRowH;
            if (row >= 0 && row < n && row < kRows) {
                frozen_ = c5::loraRecent(row);
                detail_ = true;
                return true;
            }
        }
        return false;
    }

    bool buttons(uint8_t fired) override {
        if (naming_) {
            if (fired & hal::BtnUp) kb_.moveSelection(-1);
            if (fired & hal::BtnDown) kb_.moveSelection(+1);
            if (fired & hal::BtnOk) handleKeyResult(kb_.activate());
            if (fired & hal::BtnBack) kb_.moveLeft();  // along the row; the X (Up from the top row) cancels
            return true;
        }
        if (detail_) {
            if (fired & (hal::BtnBack | hal::BtnOk)) { detail_ = false; return true; }
            return false;
        }
        return false;
    }

    bool back() override {
        if (naming_) { naming_ = false; return true; }
        if (detail_) { detail_ = false; return true; }
        return false;
    }
    bool subView() const override { return naming_ || detail_; }  // Back returns to the list here

private:
    uint32_t freqHz() const { return customHz_ ? customHz_ : kFreqPresets[freqIdx_]; }

    void start() {
        c5::loraStart(freqHz(), kSfs[sfIdx_], bw_, kSyncOpts[syncIdx_].sync);
        lastStartMs_ = millis();
    }

    void toggleRec() {
        if (c5::loraLogging()) {
            c5::loraLogStop();
            snprintf(message_, sizeof(message_), "Saved %s", fileName(c5::loraLogFile()));
            messageAt_ = millis();
        } else {
            kb_.open("Name this capture (e.g. RatTrap)", "", 24);
            naming_ = true;
        }
    }

    static const char* fileName(const char* path) {
        const char* s = strrchr(path, '/');
        return s ? s + 1 : path;
    }

    void handleKeyResult(Keyboard::Result r) {
        if (r == Keyboard::Result::Done) {
            naming_ = false;
            if (kb_.length() > 0) {
                char path[64];
                pathForLabel(kb_.text(), path, sizeof(path));
                if (c5::loraLogStart(path))
                    snprintf(message_, sizeof(message_), "Recording to %s", fileName(path));
                else
                    snprintf(message_, sizeof(message_), "No SD card");
                messageAt_ = millis();
            }
        } else if (r == Keyboard::Result::Cancel) {
            naming_ = false;
        }
    }

    bool tapNaming(int16_t x, int16_t y, const Rect& a) {
        const Keyboard::Result r = kb_.tap(x, y, a);
        if (r == Keyboard::Result::Changed) return true;
        if (r == Keyboard::Result::None) return false;
        handleKeyResult(r);
        return true;
    }

    void drawDetail(Gfx& g, const Rect& a) {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 2 * (x - a.x));
        char buf[48];
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        g.drawString("PACKET", x, static_cast<int16_t>(a.y + 6));
        g.setFont(theme::kFontText);
        g.setTextColor(frozen_.crcOk ? theme::kAccent : theme::kError);
        snprintf(buf, sizeof(buf), "%u bytes  %s", static_cast<unsigned>(frozen_.len),
                 frozen_.crcOk ? "CRC ok" : "CRC fail");
        g.drawString(buf, x, static_cast<int16_t>(a.y + 22));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        snprintf(buf, sizeof(buf), "RSSI %d dBm   SNR %d dB", frozen_.rssi, frozen_.snr);
        g.drawString(buf, x, static_cast<int16_t>(a.y + 48));

        int16_t y = static_cast<int16_t>(a.y + 70);
        g.drawFastHLine(x, y, bw, theme::kSeparator);
        y = static_cast<int16_t>(y + 8);
        g.setTextColor(theme::kText);
        // Payload as hex, 8 bytes a line (the master keeps up to sizeof(data); the SD log has it all). 8 is
        // what fits the 240 px width; 16 a line overran both the screen and the line buffer (48 chars in 40:
        // past the 13th byte snprintf was handed a wrapped size and wrote beyond the buffer, on the stack).
        uint8_t shown = frozen_.len;
        if (shown > sizeof(frozen_.data)) shown = sizeof(frozen_.data);
        constexpr uint8_t kPerLine = 8;
        char line[kPerLine * 3 + 1];  // "XX " per byte + the terminator
        for (uint8_t off = 0; off < shown; off += kPerLine) {
            size_t k = 0;
            for (uint8_t b = off; b < off + kPerLine && b < shown; ++b)
                k += static_cast<size_t>(snprintf(line + k, sizeof(line) - k, "%02X ", frozen_.data[b]));
            g.drawString(line, x, y);
            y = static_cast<int16_t>(y + 16);
        }
        if (frozen_.len > sizeof(frozen_.data)) {
            g.setTextColor(theme::kTextDim);
            g.drawString("...(full payload in the SD recording)", x, static_cast<int16_t>(y + 2));
        }
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::bottom_left);
        g.drawString("Back to the list", x, static_cast<int16_t>(a.y + a.h - 6));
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

    static constexpr int kRows = 6;
    static constexpr int16_t kRowH = 18;
    Keyboard kb_;
    bool detail_ = false;
    bool naming_ = false;
    c5::LoraPktInfo frozen_{};
    uint32_t shownMs_ = 0;
    uint32_t statusMs_ = 0;
    uint32_t lastStartMs_ = 0;
    uint32_t messageAt_ = 0;
    char message_[40] = "";
    int16_t listY_ = 0;
    int freqIdx_ = 3;  // 869.525 MHz
    uint32_t customHz_ = 0;  // a frequency from the Scanner (0 = the preset)
    uint8_t bw_ = kBw125;
    int sfIdx_ = 0;    // SF7
    int syncIdx_ = 0;  // 0x12
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraSnifferScreen;
MANTIS_SCREEN(LoraSnifferScreen)

#endif  // MANTIS_HAS_DISPLAY
