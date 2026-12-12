// Mantis - screen "Infrared": learn an IR remote button and replay it, with a live receiver-activity
// indicator (point any remote to check the wiring). A saved-remote library and a universal power-off
// sweep land here next.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "core/worker.h"
#include "hal/hal.h"
#include "tools/ir/ir.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 5000;

int g_learnEdges = 0;
void learnJob() { g_learnEdges = ir::learn(4000); }  // blocks up to 4 s on the worker task
bool g_replayOk = false;
void replayJob() { g_replayOk = ir::transmit(); }

class IrScreen : public Screen {
public:
    const char* title() const override { return "Infrared"; }
    const char* subtitle() const override { return "Capture and replay remotes"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Infrared"; }  // its own entry under Modules
    const char* icon() const override { return "monitor"; }
    uint32_t requiredCaps() const override { return hal::CapInfrared; }
    uint16_t order() const override { return 130; }

    void enter() override {
        learning_ = replaying_ = false;
        messageAt_ = 0;
    }

    bool update() override {
        if (learning_ || replaying_) {
            if (worker::consumeDone()) {
                const bool wasLearn = learning_;
                learning_ = replaying_ = false;
                if (wasLearn) {
                    if (g_learnEdges > 0) snprintf(message_, sizeof(message_), "Captured %d edges", g_learnEdges);
                    else snprintf(message_, sizeof(message_), "Nothing captured - try again");
                } else {
                    snprintf(message_, sizeof(message_), g_replayOk ? "Sent" : "Nothing to send");
                }
                messageAt_ = millis();
            }
            return true;
        }
        const uint32_t now = millis();
        if (now - lastDraw_ < 100) return false;  // ~10 Hz for the activity dot
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        list_.place(a);
        const int16_t x = static_cast<int16_t>(a.x + 12);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Infrared", x, static_cast<int16_t>(a.y + 8));

        if (learning_ || replaying_) {
            draw::spinner(g, a.x + a.w / 2, a.y + a.h / 2 - 18, 14, theme::kAccent);
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            g.drawString(learning_ ? "Learning..." : "Sending...", a.x + a.w / 2, a.y + a.h / 2 + 20);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString(learning_ ? "press a remote button" : "pointing at the device",
                         a.x + a.w / 2, a.y + a.h / 2 + 42);
            return;
        }

        char pins[40];
        snprintf(pins, sizeof(pins), "RX GPIO %d   TX GPIO %d", ir::rxPin(), ir::txPin());
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString(pins, x, static_cast<int16_t>(a.y + 30));

        // Live activity dot.
        const bool act = ir::activity();
        const int16_t cx = static_cast<int16_t>(a.x + a.w / 2);
        const int16_t cy = static_cast<int16_t>(a.y + 86);
        g.fillCircle(cx, cy, 22, act ? theme::kAccent : theme::kPanel);
        g.drawCircle(cx, cy, 22, act ? theme::kAccent : theme::kSeparator);
        g.setFont(theme::kFontText);
        g.setTextColor(act ? theme::kAccent : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(act ? "SIGNAL" : "idle", cx, static_cast<int16_t>(cy + 40));

        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kAccent);
            g.drawString(message_, cx, static_cast<int16_t>(cy + 64));
        } else if (ir::captureLen() > 0) {
            char cap[28];
            snprintf(cap, sizeof(cap), "captured: %d edges", ir::captureLen());
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString(cap, cx, static_cast<int16_t>(cy + 64));
        } else {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString("point a remote, then Learn", cx, static_cast<int16_t>(cy + 64));
        }

        draw::button(g, list_.button(0, 2), "Learn");
        draw::button(g, list_.button(1, 2), "Replay", ir::captureLen() > 0);
    }

    bool tap(int16_t x, int16_t y, const Rect& a) override {
        list_.place(a);
        if (learning_ || replaying_) return false;
        if (list_.button(0, 2).contains(x, y)) {
            if (worker::start(&learnJob)) learning_ = true;
            return true;
        }
        if (list_.button(1, 2).contains(x, y) && ir::captureLen() > 0) {
            if (worker::start(&replayJob)) replaying_ = true;
            return true;
        }
        return false;
    }

private:
    ListLayout list_;
    uint32_t lastDraw_ = 0;
    bool learning_ = false;
    bool replaying_ = false;
    char message_[32] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::IrScreen;
MANTIS_SCREEN(IrScreen)

#endif  // MANTIS_HAS_DISPLAY
