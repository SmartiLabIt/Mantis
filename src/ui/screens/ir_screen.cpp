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
                if (wasLearn) {
                    snprintf(message_, sizeof(message_),
                             g_learnEdges > 0 ? "Captured %d edges" : "Nothing captured - try again",
                             g_learnEdges);
                    if (g_learnEdges > 0) name_[0] = '\0';  // a fresh capture, not yet named/saved
                }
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
        if (learning_ || replaying_ || sweeping_) return false;
        if (naming_) return onNameKey(kb_.tap(x, y, a));
        if (picking_) return tapLibrary(x, y, a);
        const Buttons b = layout(a);
        const bool have = ir::captureLen() > 0;
        if (b.learn.contains(x, y)) {  // capture a remote button
            if (worker::start(&learnJob)) learning_ = true;
            return true;
        }
        if (b.send.contains(x, y) && have) {  // replay the loaded signal
            if (worker::start(&replayJob)) replaying_ = true;
            return true;
        }
        if (b.save.contains(x, y) && have) {  // name it, then save
            kb_.open("Name this signal (e.g. VOL+)", "", 30);
            naming_ = true;
            return true;
        }
        if (b.load.contains(x, y)) {  // pick a saved signal
            openLibrary();
            return true;
        }
        if (b.clear.contains(x, y) && have) {  // drop the loaded signal, to learn another
            ir::clearCapture();
            name_[0] = '\0';
            snprintf(message_, sizeof(message_), "Signal cleared");
            messageAt_ = millis();
            return true;
        }
        if (b.power.contains(x, y)) {  // universal power-off sweep
            if (worker::start(&sweepJob)) sweeping_ = true;
            return true;
        }
        return false;
    }

    bool back() override {
        if (naming_) { naming_ = false; return true; }
        if (picking_) { picking_ = false; return true; }
        return false;
    }

    // Joystick: while naming, drive the keyboard; otherwise let the UI move the focus ring.
    bool buttons(uint8_t fired) override {
        if (!naming_) return false;
        onNameKey(kb_.buttons(fired));  // the X (Up from the top row) cancels
        return true;
    }

    // Type a name for the capture, then save it under that name (so the library is recognisable).
    // A key from a tap or the joystick.
    bool onNameKey(Keyboard::Result r) {
        switch (r) {
            case Keyboard::Result::Done: {
                naming_ = false;
                char path[64];
                if (kb_.length() > 0 && ir::saveCaptureAs(kb_.text(), path, sizeof(path))) {
                    const char* n = strrchr(path, '/');
                    snprintf(message_, sizeof(message_), "Saved %s", n ? n + 1 : path);
                    strlcpy(name_, kb_.text(), sizeof(name_));  // now the loaded signal has a name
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
    // Explicit button rectangles, built from the bottom up, so the page reads clearly and the touch
    // targets are large: a primary Learn/Send row, a Save/Load/Clear row, then a wide power-off button.
    struct Buttons {
        Rect learn, send, save, load, clear, power;
        int16_t cardBottom;  // the status card fills the space above the buttons
    };

    Buttons layout(const Rect& a) const {
        Buttons b;
        const int16_t m = 10, gap = 7, bh = 38;
        const int16_t w = static_cast<int16_t>(a.w - 2 * m);
        int16_t y = static_cast<int16_t>(a.y + a.h - 8 - bh);
        b.power = {static_cast<int16_t>(a.x + m), y, w, bh};
        y = static_cast<int16_t>(y - gap - bh);
        const int16_t w3 = static_cast<int16_t>((w - 2 * gap) / 3);
        b.save = {static_cast<int16_t>(a.x + m), y, w3, bh};
        b.load = {static_cast<int16_t>(a.x + m + w3 + gap), y, w3, bh};
        b.clear = {static_cast<int16_t>(a.x + m + 2 * (w3 + gap)), y,
                   static_cast<int16_t>(w - 2 * (w3 + gap)), bh};
        y = static_cast<int16_t>(y - gap - bh);
        const int16_t w2 = static_cast<int16_t>((w - gap) / 2);
        b.learn = {static_cast<int16_t>(a.x + m), y, w2, bh};
        b.send = {static_cast<int16_t>(a.x + m + w2 + gap), y, static_cast<int16_t>(w - (w2 + gap)), bh};
        b.cardBottom = static_cast<int16_t>(y - gap);
        return b;
    }

    void drawMain(Gfx& g, const Rect& a) {
        const Buttons b = layout(a);
        const bool have = ir::captureLen() > 0;

        // Header: title (left), pins (right)
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Infrared", static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 6));
        char pins[28];
        snprintf(pins, sizeof(pins), "RX %d  TX %d", ir::rxPin(), ir::txPin());
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(pins, static_cast<int16_t>(a.x + a.w - 12), static_cast<int16_t>(a.y + 9));

        // Status card
        const int16_t cx0 = static_cast<int16_t>(a.x + 10);
        const int16_t cardY = static_cast<int16_t>(a.y + 30);
        const int16_t cardW = static_cast<int16_t>(a.w - 20);
        const int16_t cardH = static_cast<int16_t>(b.cardBottom - cardY);
        g.drawRoundRect(cx0, cardY, cardW, cardH, 6, theme::kSeparator);

        // Row 1: receiver activity (a quick wiring check)
        const bool act = ir::activity();
        const int16_t dotX = static_cast<int16_t>(a.x + 26);
        const int16_t r1 = static_cast<int16_t>(cardY + 22);
        g.fillCircle(dotX, r1, 8, act ? theme::kAccent : theme::kPanel);
        g.drawCircle(dotX, r1, 8, act ? theme::kAccent : theme::kSeparator);
        g.setFont(theme::kFontText);
        g.setTextColor(act ? theme::kAccent : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.drawString(act ? "SIGNAL" : "idle", static_cast<int16_t>(dotX + 15), r1);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextFaint);
        g.setTextDatum(lgfx::textdatum_t::middle_right);
        g.drawString("receiver", static_cast<int16_t>(a.x + a.w - 22), r1);

        g.drawFastHLine(static_cast<int16_t>(a.x + 18), static_cast<int16_t>(cardY + 40),
                        static_cast<int16_t>(a.w - 36), theme::kSeparator);

        // Row 2: the loaded signal (what Send will transmit)
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Loaded signal", static_cast<int16_t>(a.x + 20), static_cast<int16_t>(cardY + 48));
        char val[44];
        if (have)
            snprintf(val, sizeof(val), "%s  (%d edges)", name_[0] ? name_ : "learned, unsaved",
                     ir::captureLen());
        else
            strlcpy(val, "none - tap Learn to capture", sizeof(val));
        g.setFont(theme::kFontBold);
        g.setTextColor(have ? theme::kText : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, val, static_cast<int16_t>(a.x + 20), static_cast<int16_t>(cardY + 64),
                     static_cast<int16_t>(a.w - 40));

        // Row 3: the last action's result (transient)
        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::fitted(g, message_, static_cast<int16_t>(a.x + 20), static_cast<int16_t>(cardY + 84),
                         static_cast<int16_t>(a.w - 40));
        }

        // Buttons
        draw::button(g, b.learn, "Learn");
        draw::button(g, b.send, "Send", have);
        draw::button(g, b.save, "Save", have);
        draw::button(g, b.load, "Load");
        draw::button(g, b.clear, "Clear", have);
        draw::button(g, b.power, "Universal power-off");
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
        if (ir::loadCapture(path)) {
            snprintf(message_, sizeof(message_), "Loaded %d edges - tap Send", ir::captureLen());
            strlcpy(name_, picks_[row].name, sizeof(name_));  // show which signal is loaded
            if (char* dot = strstr(name_, ".txt")) *dot = '\0';
        } else {
            snprintf(message_, sizeof(message_), "Could not read that signal");
        }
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
    char name_[32] = "";  // the loaded/last signal's name, shown persistently ("" = freshly learned)
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::IrScreen;
MANTIS_SCREEN(IrScreen)

#endif  // MANTIS_HAS_DISPLAY
