// Mantis - screen "Infrared": learn an IR remote button, replay it, save it to the SD card and load a
// saved one back, plus a universal power-off sweep (TV-B-Gone style). A live receiver-activity
// indicator helps check the wiring.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>
#include <SD.h>

#include <cstdio>
#include <cstring>

#include "core/worker.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/ir/ir.h"
#include "ui/draw.h"
#include "ui/keyboard.h"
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
void sweepJob() { ir::powerOffSweep(); }  // blocks for a couple of seconds on the worker task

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
        learning_ = replaying_ = sweeping_ = picking_ = naming_ = false;
        messageAt_ = 0;
    }

    bool update() override {
        if (learning_ || replaying_ || sweeping_) {
            if (worker::consumeDone()) {
                const bool wasLearn = learning_;
                const bool wasSweep = sweeping_;
                learning_ = replaying_ = sweeping_ = false;
                if (wasLearn)
                    snprintf(message_, sizeof(message_),
                             g_learnEdges > 0 ? "Captured %d edges" : "Nothing captured - try again",
                             g_learnEdges);
                else if (wasSweep)
                    snprintf(message_, sizeof(message_), "Sent %d power codes", ir::powerOffCodes());
                else
                    snprintf(message_, sizeof(message_), g_replayOk ? "Sent" : "Nothing to send");
                messageAt_ = millis();
            }
            return true;
        }
        if (picking_ || naming_) return false;  // static; redraws on tap
        const uint32_t now = millis();
        if (now - lastDraw_ < 100) return false;  // ~10 Hz for the activity dot
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        list_.place(a);
        if (learning_ || replaying_ || sweeping_) {
            draw::spinner(g, a.x + a.w / 2, a.y + a.h / 2 - 18, 14, theme::kAccent);
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            const char* label = learning_ ? "Learning..." : (sweeping_ ? "Power off..." : "Sending...");
            g.drawString(label, a.x + a.w / 2, a.y + a.h / 2 + 20);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            if (sweeping_) {
                char p[24];
                snprintf(p, sizeof(p), "%d / %d codes", ir::powerOffProgress(), ir::powerOffCodes());
                g.drawString(p, a.x + a.w / 2, a.y + a.h / 2 + 42);
            } else {
                g.drawString(learning_ ? "press a remote button" : "pointing at the device",
                             a.x + a.w / 2, a.y + a.h / 2 + 42);
            }
            return;
        }
        if (naming_) { kb_.draw(g, a); return; }
        if (picking_) { drawLibrary(g, a); return; }
        drawMain(g, a);
    }

    bool tap(int16_t x, int16_t y, const Rect& a) override {
        list_.place(a);
        if (learning_ || replaying_ || sweeping_) return false;
        if (naming_) return tapNaming(x, y, a);
        if (picking_) return tapLibrary(x, y, a);
        if (powerRect(a).contains(x, y)) {  // Universal power-off sweep
            if (worker::start(&sweepJob)) sweeping_ = true;
            return true;
        }
        if (list_.button(0, 4).contains(x, y)) {  // Learn
            if (worker::start(&learnJob)) learning_ = true;
            return true;
        }
        if (list_.button(1, 4).contains(x, y) && ir::captureLen() > 0) {  // Replay
            if (worker::start(&replayJob)) replaying_ = true;
            return true;
        }
        if (list_.button(2, 4).contains(x, y) && ir::captureLen() > 0) {  // Save: name it first
            kb_.open("Name this signal (e.g. TV power)", "", 30);
            naming_ = true;
            return true;
        }
        if (list_.button(3, 4).contains(x, y)) {  // Load from the library
            openLibrary();
            return true;
        }
        return false;
    }

    bool back() override {
        if (naming_) { naming_ = false; return true; }
        if (picking_) { picking_ = false; return true; }
        return false;
    }

    // Type a name for the capture, then save it under that name (so the library is recognisable).
    bool tapNaming(int16_t x, int16_t y, const Rect& a) {
        switch (kb_.tap(x, y, a)) {
            case Keyboard::Result::Done: {
                naming_ = false;
                char path[64];
                if (kb_.length() > 0 && ir::saveCaptureAs(kb_.text(), path, sizeof(path))) {
                    const char* n = strrchr(path, '/');
                    snprintf(message_, sizeof(message_), "Saved %s", n ? n + 1 : path);
                } else {
                    snprintf(message_, sizeof(message_), "Not saved");
                }
                messageAt_ = millis();
                return true;
            }
            case Keyboard::Result::Cancel:
                naming_ = false;
                return true;
            case Keyboard::Result::Changed:
                return true;
            case Keyboard::Result::None:
                return false;
        }
        return false;
    }

private:
    void drawMain(Gfx& g, const Rect& a) {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Infrared", x, static_cast<int16_t>(a.y + 8));
        char pins[40];
        snprintf(pins, sizeof(pins), "RX GPIO %d   TX GPIO %d", ir::rxPin(), ir::txPin());
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString(pins, x, static_cast<int16_t>(a.y + 30));

        const bool act = ir::activity();
        const int16_t cx = static_cast<int16_t>(a.x + a.w / 2);
        const int16_t cy = static_cast<int16_t>(a.y + 84);
        g.fillCircle(cx, cy, 20, act ? theme::kAccent : theme::kPanel);
        g.drawCircle(cx, cy, 20, act ? theme::kAccent : theme::kSeparator);
        g.setFont(theme::kFontText);
        g.setTextColor(act ? theme::kAccent : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(act ? "SIGNAL" : "idle", cx, static_cast<int16_t>(cy + 36));

        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kAccent);
            draw::fitted(g, message_, x, static_cast<int16_t>(cy + 56), static_cast<int16_t>(a.w - 2 * x));
        } else {
            char cap[28];
            if (ir::captureLen() > 0) snprintf(cap, sizeof(cap), "captured: %d edges", ir::captureLen());
            else snprintf(cap, sizeof(cap), "point a remote, then Learn");
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString(cap, cx, static_cast<int16_t>(cy + 58));
        }

        draw::button(g, powerRect(a), "Universal power-off");

        draw::button(g, list_.button(0, 4), "Learn");
        draw::button(g, list_.button(1, 4), "Send", ir::captureLen() > 0);
        draw::button(g, list_.button(2, 4), "Save", ir::captureLen() > 0);
        draw::button(g, list_.button(3, 4), "Load");
    }

    // A full-width button just above the Learn/Send/Save/Load row; a 5th button in that row would be
    // too narrow on the 240 px display and its label would be clipped.
    Rect powerRect(const Rect& a) const {
        const int16_t m = 20;
        const int16_t h = 32;
        const int16_t y = static_cast<int16_t>(a.y + a.h - ListLayout::kFooterHeight - h - 12);
        return {static_cast<int16_t>(a.x + m), y, static_cast<int16_t>(a.w - 2 * m), h};
    }

    // ---- saved-signal library (/mantis/ir) ----------------------------------------------------

    struct Pick {
        char name[40];
    };
    static constexpr int kMaxPick = 32;

    void openLibrary() {
        pickCount_ = 0;
        if (sdcard::mounted()) {
            File d = SD.open("/mantis/ir");
            if (d && d.isDirectory()) {
                for (File f = d.openNextFile(); f && pickCount_ < kMaxPick; f = d.openNextFile()) {
                    const char* fn = f.name();
                    const char* slash = strrchr(fn, '/');
                    const char* base = slash ? slash + 1 : fn;
                    if (!f.isDirectory() && strstr(base, ".txt") != nullptr)
                        strlcpy(picks_[pickCount_++].name, base, sizeof(picks_[0].name));
                    f.close();
                }
            }
            if (d) d.close();
        }
        pickList_.reset();
        picking_ = true;
    }

    void drawLibrary(Gfx& g, const Rect& a) {
        pickList_.place(a);
        pickList_.clamp(pickCount_);
        const Rect& h = pickList_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kText);
        g.drawString("Saved signals (/mantis/ir)", h.x + 8, h.y + h.h / 2);
        if (pickCount_ == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(sdcard::mounted() ? "None saved yet." : "No SD card.",
                         pickList_.row(0).x + 8, pickList_.row(0).y + 10);
        }
        for (int v = 0; v < pickList_.rows() && pickList_.first() + v < pickCount_; ++v) {
            const Rect r = pickList_.row(v);
            char disp[40];  // show the name without the .txt extension
            strlcpy(disp, picks_[pickList_.first() + v].name, sizeof(disp));
            if (char* dot = strstr(disp, ".txt")) *dot = '\0';
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            draw::fitted(g, disp, r.x + 8, r.y + r.h / 2, static_cast<int16_t>(r.w - 16));
            g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
        }
        pickList_.drawFrame(g, pickCount_);
        draw::arrowButton(g, pickList_.button(0, 3), true, pickList_.canPage(-1, pickCount_));
        draw::arrowButton(g, pickList_.button(1, 3), false, pickList_.canPage(+1, pickCount_));
        draw::button(g, pickList_.button(2, 3), "Back");
    }

    bool tapLibrary(int16_t x, int16_t y, const Rect& a) {
        pickList_.place(a);
        if (pickList_.button(0, 3).contains(x, y)) return pickList_.page(-1, pickCount_);
        if (pickList_.button(1, 3).contains(x, y)) return pickList_.page(+1, pickCount_);
        if (pickList_.button(2, 3).contains(x, y)) { picking_ = false; return true; }
        const int row = pickList_.hit(x, y, pickCount_);
        if (row < 0 || row >= pickCount_) return false;
        char path[64];
        snprintf(path, sizeof(path), "/mantis/ir/%s", picks_[row].name);
        picking_ = false;
        if (ir::loadCapture(path)) snprintf(message_, sizeof(message_), "Loaded %d edges - tap Replay", ir::captureLen());
        else snprintf(message_, sizeof(message_), "Could not read that signal");
        messageAt_ = millis();
        return true;
    }

    ListLayout list_;
    ListLayout pickList_;
    Keyboard kb_;
    uint32_t lastDraw_ = 0;
    bool learning_ = false;
    bool replaying_ = false;
    bool sweeping_ = false;
    bool picking_ = false;
    bool naming_ = false;
    Pick picks_[kMaxPick];
    int pickCount_ = 0;
    char message_[40] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::IrScreen;
MANTIS_SCREEN(IrScreen)

#endif  // MANTIS_HAS_DISPLAY
