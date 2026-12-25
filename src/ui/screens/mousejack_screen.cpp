// Mantis - screen "Mousejack": wireless mouse/keyboard dongles detected on 2.4 GHz, with keystroke
// injection into a selected one (the MouseJack attack on receivers that accept unencrypted keystrokes).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/link/link.h"  // the capture streams from the C5 to this board's SD
#include "tools/mousejack/mousejack.h"
#include "ui/draw.h"
#include "ui/keyboard.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 5000;

class MousejackScreen : public Screen {
public:
    const char* title() const override { return "Mousejack"; }
    const char* subtitle() const override { return "Dongles, and keystroke injection (nRF24)"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "nRF24"; }  // the nRF24 module hub
    const char* icon() const override { return "device"; }
    uint32_t requiredCaps() const override { return hal::CapNrf24; }
    uint16_t order() const override { return 115; }

    void enter() override {
        sel_ = -1;
        typing_ = false;
        messageAt_ = 0;
        mousejack::start();
    }
    void leave() override {
        if (c5::mousejackCapturing()) c5::mousejackCaptureStop();  // close the SD file
        mousejack::stop();
    }

    bool update() override {
        if (typing_) return false;  // static; redraws on tap
        const uint32_t now = millis();
        if (now - lastDraw_ < 400) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        if (typing_) { kb_.draw(g, a); return; }
        const int16_t x = static_cast<int16_t>(a.x + 12);

        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Dongles found", x, static_cast<int16_t>(a.y + 8));

        if (!mousejack::present()) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kError);
            draw::fitted(g, "No radio on SPI (check wiring)", x, static_cast<int16_t>(a.y + a.h / 2),
                         static_cast<int16_t>(a.w - 24));
            return;
        }

        const mousejack::Registry& r = mousejack::registry();

        char head[40];
        if (c5::mousejackCapturing())
            snprintf(head, sizeof(head), "REC %lu  ch %u", static_cast<unsigned long>(c5::mousejackCaptureCount()),
                     mousejack::channel());
        else
            snprintf(head, sizeof(head), "ch %u  -  %d found", mousejack::channel(), r.count());
        g.setFont(theme::kFontSmall);
        g.setTextColor(c5::mousejackCapturing() ? theme::kError : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(head, static_cast<int16_t>(a.x + a.w - 12), static_cast<int16_t>(a.y + 12));

        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::fitted(g, message_, x, static_cast<int16_t>(a.y + 28), static_cast<int16_t>(a.w - 24));
        }

        int16_t y = static_cast<int16_t>(a.y + 46);
        rowH_ = 24;
        rowsTop_ = y;
        maxRows_ = (a.y + a.h - 50 - y) / rowH_;
        char buf[40];
        for (int i = 0; i < r.count() && i < maxRows_; ++i) {
            const mousejack::Device& d = r.at(i);
            if (i == sel_) {
                g.fillRoundRect(x - 4, static_cast<int16_t>(y - 2), static_cast<int16_t>(a.w - 2 * x + 8),
                                static_cast<int16_t>(rowH_ - 2), 4, theme::kPanelSel);
            }
            snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X", d.address[0], d.address[1],
                     d.address[2], d.address[3], d.address[4]);
            g.setFont(theme::kFontBold);
            g.setTextColor(i == sel_ ? theme::kAccent : theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(buf, x, y);
            snprintf(buf, sizeof(buf), "ch %u   %u pkt", d.channel, d.packets);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(buf, static_cast<int16_t>(a.x + a.w - 12), static_cast<int16_t>(y + 2));
            y = static_cast<int16_t>(y + rowH_);
        }

        if (r.count() == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, "Scanning the band for dongles...", x, static_cast<int16_t>(a.y + 46),
                         static_cast<int16_t>(a.w - 24));
        }

        // Footer: Inject (needs a selected dongle) and Capture/Stop (streams packets to the SD).
        draw::button(g, injectButton(a), "Inject", sel_ >= 0);
        draw::button(g, captureButton(a), c5::mousejackCapturing() ? "Stop REC" : "Capture");
    }

    bool tap(int16_t x, int16_t y, const Rect& a) override {
        if (typing_) return onKey(kb_.tap(x, y, a));
        const mousejack::Registry& r = mousejack::registry();
        if (injectButton(a).contains(x, y)) {
            if (sel_ >= 0 && sel_ < r.count()) {
                kb_.open("Keystrokes to inject", "", 48);
                typing_ = true;
            }
            return true;
        }
        if (captureButton(a).contains(x, y)) {  // toggle packet capture to the SD
            if (c5::mousejackCapturing()) {
                c5::mousejackCaptureStop();
                const char* name = strrchr(c5::mousejackCaptureFile(), '/');
                snprintf(message_, sizeof(message_), "Saved %lu pkts to %s",
                         static_cast<unsigned long>(c5::mousejackCaptureCount()),
                         name ? name + 1 : c5::mousejackCaptureFile());
            } else if (!c5::mousejackCaptureStart()) {
                snprintf(message_, sizeof(message_), "No SD card to capture to.");
            } else {
                snprintf(message_, sizeof(message_), "Capturing to /mantis/nrf24 ...");
            }
            messageAt_ = millis();
            return true;
        }
        // A tap on a device row selects it.
        if (y >= rowsTop_ && rowH_ > 0) {
            const int i = (y - rowsTop_) / rowH_;
            if (i >= 0 && i < r.count() && i < maxRows_) {
                sel_ = i;
                return true;
            }
        }
        return false;
    }

    // Joystick: while typing, drive the keyboard; otherwise let the UI move the focus ring.
    bool buttons(uint8_t fired) override {
        if (!typing_) return false;
        onKey(kb_.buttons(fired));  // the X (Up from the top row) cancels
        return true;
    }

private:
    Rect injectButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 44), static_cast<int16_t>((a.w - 30) / 2), 38};
    }
    Rect captureButton(const Rect& a) const {
        const int16_t w = static_cast<int16_t>((a.w - 30) / 2);
        return {static_cast<int16_t>(a.w - 12 - w), static_cast<int16_t>(a.y + a.h - 44), w, 38};
    }

    // A key of the keyboard, from a tap or the joystick: OK injects the text into the selected dongle.
    bool onKey(Keyboard::Result result) {
        switch (result) {
            case Keyboard::Result::Done: {
                typing_ = false;
                const mousejack::Registry& r = mousejack::registry();
                if (kb_.length() > 0 && sel_ >= 0 && sel_ < r.count()) {
                    const mousejack::Device& d = r.at(sel_);
                    mousejack::inject(d.address, d.channel, kb_.text());
                    snprintf(message_, sizeof(message_), "Injected %u keys to %02X:%02X:%02X:%02X:%02X",
                             static_cast<unsigned>(kb_.length()), d.address[0], d.address[1], d.address[2],
                             d.address[3], d.address[4]);
                    messageAt_ = millis();
                }
                return true;
            }
            case Keyboard::Result::Cancel:
                typing_ = false;
                return true;
            case Keyboard::Result::Changed:
                return true;
            case Keyboard::Result::None:
                return false;
        }
        return false;
    }

    bool back() override {
        if (typing_) { typing_ = false; return true; }
        return false;
    }

    Keyboard kb_;
    uint32_t lastDraw_ = 0;
    bool typing_ = false;
    int sel_ = -1;
    int16_t rowsTop_ = 0;
    int16_t rowH_ = 24;
    int maxRows_ = 0;
    char message_[48] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::MousejackScreen;
MANTIS_SCREEN(MousejackScreen)

#endif  // MANTIS_HAS_DISPLAY
