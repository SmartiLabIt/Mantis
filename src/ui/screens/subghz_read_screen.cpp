// Mantis - screen "Read / Replay": capture a Sub-GHz OOK remote on the CC1101 (on the C5, driven over
// the link), show its decoded fixed code (EV1527 / PT2262) or raw size, replay it, and save it under a
// label to /mantis/subghz on the SD card (the "Saved signals" tool replays them later). Responsible
// use: your own remotes only (gate, garage, doorbell).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/link/link.h"  // c5::subghz* - the CC1101 is on the C5
#include "ui/draw.h"
#include "ui/keyboard.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

#include "subghz_store.h"  // save/load captures to /mantis/subghz on the SD

namespace mantis::ui {

namespace {

// Common Sub-GHz ISM frequencies (Hz) cycled by the Freq button. 433.92 is the usual gate/garage band.
constexpr uint32_t kFreqPresets[] = {315000000u, 390000000u, 433920000u, 868350000u, 915000000u};
constexpr int kFreqCount = static_cast<int>(sizeof(kFreqPresets) / sizeof(kFreqPresets[0]));
constexpr uint32_t kLearnMs = 5000;  // listen window per Listen press (the C5 returns early on a capture)

class SubghzReadScreen : public Screen {
public:
    const char* title() const override { return "Read / Replay"; }
    const char* subtitle() const override { return "Capture, replay and save a remote"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Sub-GHz"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapSubghz; }
    uint16_t order() const override { return 140; }  // the Sub-GHz section sits after Infrared, before LoRa

    void enter() override {
        listening_ = false;
        naming_ = false;
        saving_ = false;
        sentMs_ = 0;
        message_[0] = '\0';
        c5::subghzRequest();  // ask the C5 for its current status (present, frequency, RSSI)
    }

    // The CC1101 and the W5500 share the one SPI bus on the C5. Using Sub-GHz takes it from the wired
    // Ethernet, so bring the Ethernet back up on the way out - the LAN icon returns if a cable is in.
    void leave() override { c5::ethUp(); }

    bool update() override {
        const uint32_t now = millis();
        if (naming_) return false;  // the keyboard drives itself; nothing to poll
        // Saving: the C5 streams the capture's edges back; write them to SD once the transfer completes.
        if (saving_ && c5::subghzCapMs() != saveReqMs_) {
            saving_ = false;
            char path[80];
            if (c5::subghzCapN() > 0 &&
                subghzstore::save(label_, c5::subghzStatus().freqHz, c5::subghzCapBuf(), c5::subghzCapN(),
                                  path, sizeof(path))) {
                const char* nm = strrchr(path, '/');
                snprintf(message_, sizeof(message_), "Saved %s", nm ? nm + 1 : path);
            } else {
                snprintf(message_, sizeof(message_), "Save failed (SD card?)");
            }
            messageAt_ = now;
            return true;
        }
        if (saving_ && now - saveReqMs_ > 4000) {  // transfer timed out
            saving_ = false;
            snprintf(message_, sizeof(message_), "Save failed (no answer)");
            messageAt_ = now;
            return true;
        }
        // Redraw whenever a new status arrives (Freq change, RSSI, capture) - makes Freq visibly work.
        if (c5::subghzStatusMs() != shownStatusMs_) {
            shownStatusMs_ = c5::subghzStatusMs();
            const uint32_t f = c5::subghzStatus().freqHz;
            for (int i = 0; i < kFreqCount; ++i)
                if (kFreqPresets[i] == f) {
                    freqIdx_ = i;
                    break;
                }
            if (listening_ && now - learnSentMs_ >= 300) listening_ = false;  // the real learn reply
            return true;
        }
        if (listening_ && now - learnSentMs_ > kLearnMs + 4000) {  // safety timeout (no reply)
            listening_ = false;
            return true;
        }
        if (sentMs_ != 0 && now - sentMs_ > 1500) {  // clear the "Sent" flash
            sentMs_ = 0;
            return true;
        }
        if (message_[0] != '\0' && now - messageAt_ > 2500) {  // clear a status message
            message_[0] = '\0';
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        if (naming_) {  // typing a label for the save
            kb_.draw(g, a);
            return;
        }
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 2 * (x - a.x));
        const link::SubghzStatus& s = c5::subghzStatus();
        const bool haveStatus = c5::subghzStatusMs() != 0;
        const bool haveCapture = haveStatus && s.capEdges > 0;
        char buf[52];

        // Header label above the frequency: CAPTURED once a signal is in, else the band label.
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (haveCapture) {
            g.setTextColor(theme::kAccent);
            g.drawString("CAPTURED", x, static_cast<int16_t>(a.y + 6));
        } else {
            g.setTextColor(theme::kTextDim);
            g.drawString("FREQUENCY", x, static_cast<int16_t>(a.y + 6));
        }

        // Frequency, big.
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        const uint32_t fhz = haveStatus ? s.freqHz : kFreqPresets[freqIdx_];
        snprintf(buf, sizeof(buf), "%.3f MHz", fhz / 1000000.0);
        g.drawString(buf, x, static_cast<int16_t>(a.y + 24));

        // Presence / RSSI, top right.
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        const int16_t rrx = static_cast<int16_t>(a.x + a.w - 12);
        if (!haveStatus) {
            g.setTextColor(theme::kTextDim);
            g.drawString("link...", rrx, static_cast<int16_t>(a.y + 24));
        } else if (!s.present) {
            g.setTextColor(theme::kError);
            g.drawString("no CC1101", rrx, static_cast<int16_t>(a.y + 24));
        } else {
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "%d dBm", s.rssi);
            g.drawString(buf, rrx, static_cast<int16_t>(a.y + 24));
        }

        // RSSI bar.
        int16_t y = static_cast<int16_t>(a.y + 50);
        if (haveStatus && s.present) {
            g.drawRoundRect(x, y, bw, 10, 3, theme::kSeparator);
            int pct = (static_cast<int>(s.rssi) + 110) * 100 / 80;  // ~-110..-30 dBm -> 0..100
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            const int16_t fill = static_cast<int16_t>((bw - 4) * pct / 100);
            if (fill > 0) g.fillRoundRect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), fill, 6, 2,
                                          theme::kAccent);
        }
        y = static_cast<int16_t>(y + 22);
        g.drawFastHLine(x, y, bw, theme::kSeparator);
        y = static_cast<int16_t>(y + 12);

        // Result / status: a short bold headline, then a wrapped explanation (no truncated phrases).
        g.setTextDatum(lgfx::textdatum_t::top_left);
        const int16_t y2 = static_cast<int16_t>(y + 22);
        g.setFont(theme::kFontBold);
        if (message_[0] != '\0') {
            g.setTextColor(theme::kAccent);
            draw::wrapped(g, message_, x, y, bw, 18);
        } else if (sentMs_ != 0) {
            g.setTextColor(theme::kAccent);
            g.drawString("Sent!", x, y);
        } else if (listening_) {
            g.setTextColor(theme::kWarning);
            g.drawString("Listening...", x, y);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "Press your remote now, close to the antenna.", x, y2, bw, 16);
        } else if (!haveCapture) {
            g.setTextColor(theme::kTextDim);
            g.drawString("Ready", x, y);
            g.setFont(theme::kFontSmall);
            draw::wrapped(g, "Press Listen, then press your remote.", x, y2, bw, 16);
        } else if (s.bits > 0) {
            g.setTextColor(theme::kAccent);
            g.drawString("EV1527 / PT2262", x, y);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kText);
            snprintf(buf, sizeof(buf), "code 0x%lX,  %u bits", static_cast<unsigned long>(s.code), s.bits);
            draw::wrapped(g, buf, x, y2, bw, 16);
        } else {
            g.setTextColor(theme::kText);
            snprintf(buf, sizeof(buf), "Raw signal: %u edges", s.capEdges);
            g.drawString(buf, x, y);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "Not a known fixed code, but Replay still transmits it.", x, y2, bw, 16);
        }

        // Footer: two rows of two, so the labels fit whole. Listen / Replay above, Save / Freq below.
        const Btns bt = btns(a);
        const bool canUse = haveCapture && s.present && !listening_;
        draw::button(g, bt.listen, "Listen", !listening_);
        draw::button(g, bt.replay, "Replay", canUse);
        draw::button(g, bt.save, "Save", canUse);
        draw::button(g, bt.freq, "Freq", !listening_);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (naming_) return tapNaming(tx, ty, a);
        const Btns bt = btns(a);
        const link::SubghzStatus& s = c5::subghzStatus();
        const bool haveCapture = c5::subghzStatusMs() != 0 && s.capEdges > 0;
        if (bt.listen.contains(tx, ty) && !listening_) {
            shownStatusMs_ = c5::subghzStatusMs();  // wait for the learn reply, not earlier replies
            learnSentMs_ = millis();
            listening_ = true;
            sentMs_ = 0;
            message_[0] = '\0';
            c5::subghzLearn(kLearnMs);
            return true;
        }
        if (bt.replay.contains(tx, ty) && haveCapture && s.present && !listening_) {
            c5::subghzReplay();
            sentMs_ = millis();  // flash "Sent"
            return true;
        }
        if (bt.save.contains(tx, ty) && haveCapture && s.present && !listening_) {
            kb_.open("Name this signal (e.g. Gate)", "", 24);  // then save under that label
            naming_ = true;
            return true;
        }
        if (bt.freq.contains(tx, ty) && !listening_) {
            freqIdx_ = (freqIdx_ + 1) % kFreqCount;
            c5::subghzSetFreq(kFreqPresets[freqIdx_]);
            return true;
        }
        return false;
    }

    // Joystick: while typing, drive the keyboard; otherwise let the UI move the focus ring.
    bool buttons(uint8_t fired) override {
        if (!naming_) return false;
        if (fired & hal::BtnUp) kb_.moveSelection(-1);
        if (fired & hal::BtnDown) kb_.moveSelection(+1);
        if (fired & hal::BtnOk) handleKeyResult(kb_.activate());
        if (fired & hal::BtnBack) {
            naming_ = false;
        }
        return true;
    }

    bool back() override {
        if (naming_) {
            naming_ = false;
            return true;
        }
        return false;
    }

private:
    bool tapNaming(int16_t x, int16_t y, const Rect& a) {
        const Keyboard::Result r = kb_.tap(x, y, a);
        if (r == Keyboard::Result::Changed) return true;
        if (r == Keyboard::Result::None) return false;
        handleKeyResult(r);
        return true;
    }

    void handleKeyResult(Keyboard::Result r) {
        if (r == Keyboard::Result::Done) {
            naming_ = false;
            if (kb_.length() > 0) {
                strlcpy(label_, kb_.text(), sizeof(label_));
                saveReqMs_ = c5::subghzCapMs();  // wait for the next capture transfer to complete
                c5::requestSubghzCap();           // the C5 streams the capture's edges back
                saving_ = true;
            }
        } else if (r == Keyboard::Result::Cancel) {
            naming_ = false;
        }
    }

    // Four footer buttons in two rows of two, so the labels fit whole (they do not at 1/4 width).
    struct Btns {
        Rect listen, replay, save, freq;
    };
    static Btns btns(const Rect& a) {
        Btns b;
        const int16_t m = 10, gap = 8, bh = 40;
        const int16_t bw = static_cast<int16_t>((a.w - 2 * m - gap) / 2);
        int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        b.save = {static_cast<int16_t>(a.x + m), y, bw, bh};
        b.freq = {static_cast<int16_t>(a.x + m + bw + gap), y, bw, bh};
        y = static_cast<int16_t>(y - gap - bh);
        b.listen = {static_cast<int16_t>(a.x + m), y, bw, bh};
        b.replay = {static_cast<int16_t>(a.x + m + bw + gap), y, bw, bh};
        return b;
    }

    Keyboard kb_;
    bool listening_ = false;
    bool naming_ = false;
    bool saving_ = false;
    uint32_t shownStatusMs_ = 0;
    uint32_t learnSentMs_ = 0;
    uint32_t sentMs_ = 0;
    uint32_t saveReqMs_ = 0;
    uint32_t messageAt_ = 0;
    char label_[28] = "";
    char message_[40] = "";
    int freqIdx_ = 2;  // start on 433.92 MHz (the C5's default)
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::SubghzReadScreen;
MANTIS_SCREEN(SubghzReadScreen)

#endif  // MANTIS_HAS_DISPLAY
