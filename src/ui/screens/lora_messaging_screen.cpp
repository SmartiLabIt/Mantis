// Mantis - screen "Messaging": short text between Mantis units over LoRa, on a private encrypted channel
// (the loramsg tool; the SX1262 is on the C5, driven over the link). The chat shows the messages, newest
// at the bottom: ours with their state (sending, delivered with the signal of the reply, no reply, no
// airtime left), the others' with the sender's name and signal. Write opens the keyboard; Setup sets this
// unit's name, the channel, its key and the frequency - units read each other with the same three. While
// the screen is open the receive runs; leaving stops it. Fourth of the LoRa tools (see docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/loramsg/loramsg.h"
#include "ui/draw.h"
#include "ui/keyboard.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

namespace msg = ::mantis::messaging;

constexpr int16_t kLineH = 16;  // the small font's line pitch
constexpr int kMaxLines = 10;

// Word-wrap `text` to `maxW` pixels with the current font: the start and length of each line.
int wrapLines(Gfx& g, const char* text, int16_t maxW, const char* starts[], int lens[], int maxLines) {
    int n = 0;
    const char* p = text;
    char buf[160];
    while (*p != '\0' && n < maxLines) {
        while (*p == ' ') ++p;
        if (*p == '\0') break;
        int len = 0, lastSpace = -1;
        for (;;) {  // grow the line while it fits
            if (p[len] == '\0') break;
            const int next = len + 1;
            if (next >= static_cast<int>(sizeof(buf))) break;
            memcpy(buf, p, next);
            buf[next] = '\0';
            if (g.textWidth(buf) > maxW) break;
            if (p[len] == ' ') lastSpace = len;
            len = next;
        }
        if (len == 0) len = 1;  // a single character wider than the line: take it anyway
        else if (p[len] != '\0' && p[len] != ' ' && lastSpace > 0) len = lastSpace;  // break at a word
        starts[n] = p;
        lens[n] = len;
        ++n;
        p += len;
    }
    return n;
}

class LoraMessagingScreen : public Screen {
public:
    const char* title() const override { return "Messaging"; }
    const char* subtitle() const override { return "Mantis to Mantis text"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 154; }

    void enter() override {
        setup_ = false;
        typing_ = Typing::None;
        scroll_ = 0;
        note_[0] = '\0';
        msg::start();
    }
    void leave() override { msg::stop(); }

    bool update() override {
        if (typing_ != Typing::None) return false;  // the keyboard redraws on its own keys
        const uint32_t now = millis();
        bool redraw = false;
        if (msg::changes() != seenChanges_) {
            if (scroll_ > 0 && msg::count() > seenCount_) scroll_ += msg::count() - seenCount_;  // keep the view
            seenChanges_ = msg::changes();
            seenCount_ = msg::count();
            redraw = true;
        }
        if (note_[0] != '\0' && now - noteAt_ > 3000) {
            note_[0] = '\0';
            redraw = true;
        }
        if (now - lastDrawMs_ >= 1000) {  // the airtime and the radio state move on their own
            lastDrawMs_ = now;
            redraw = true;
        }
        return redraw;
    }

    void draw(Gfx& g, const Rect& a) override {
        if (typing_ != Typing::None) {
            kb_.draw(g, a);
            return;
        }
        if (setup_) {
            drawSetup(g, a);
            return;
        }
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 24);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        const msg::Settings& s = msg::settings();
        char buf[64];

        // Header: channel and frequency, then this unit's name and the airtime left this hour.
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        snprintf(buf, sizeof(buf), "#%s", s.channel);
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 4), static_cast<int16_t>(bw - 90));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        snprintf(buf, sizeof(buf), "%.3f MHz", msg::freqAt(s.freqIdx) / 1000000.0);
        g.drawString(buf, rx, static_cast<int16_t>(a.y + 6));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (note_[0] != '\0') {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, note_, sizeof(buf));
        } else if (!msg::radioUp()) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Starting the radio...", sizeof(buf));
        } else {
            const uint32_t budget = msg::dutyBudgetMs(), used = msg::dutyUsedMs();
            const uint32_t left = budget > used ? budget - used : 0;
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "%s  -  air left %lu.%lu s", s.name, static_cast<unsigned long>(left / 1000),
                     static_cast<unsigned long>((left % 1000) / 100));
        }
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 26), bw);
        g.drawFastHLine(x, static_cast<int16_t>(a.y + 44), bw, theme::kSeparator);

        // The chat, newest at the bottom, from the scroll position up.
        const Rect list = listArea(a);
        const int n = msg::count();
        canUp_ = false;
        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "No messages yet. Write one: every Mantis on the same channel, key and frequency "
                             "reads it, and answers so you see it delivered.",
                          x, list.y, bw, kLineH);
        }
        int16_t bottom = static_cast<int16_t>(list.y + list.h);
        for (int i = n - 1 - scroll_; i >= 0; --i) {
            const msg::Message& m = msg::at(i);
            const char* starts[kMaxLines];
            int lens[kMaxLines];
            g.setFont(theme::kFontSmall);
            const int lines = wrapLines(g, m.text, bw, starts, lens, kMaxLines);
            const int16_t h = static_cast<int16_t>(kLineH * (1 + lines) + 6);
            if (bottom - h < list.y) {
                canUp_ = true;  // older messages above
                break;
            }
            bottom = static_cast<int16_t>(bottom - h);
            drawMessage(g, m, x, bottom, bw, starts, lens, lines);
            if (i == 0) canUp_ = false;
        }

        // Footer: scroll, Write, Setup.
        const Btns b = btns(a);
        draw::arrowButton(g, b.up, true, canUp_);
        draw::arrowButton(g, b.down, false, scroll_ > 0);
        draw::button(g, b.write, "Write", !msg::sending());
        draw::button(g, b.setup, "Setup", true);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (typing_ != Typing::None) {
            const Keyboard::Result r = kb_.tap(tx, ty, a);
            if (r == Keyboard::Result::None) return false;
            if (r != Keyboard::Result::Changed) finishTyping(r);
            return true;
        }
        if (setup_) return tapSetup(tx, ty, a);
        const Btns b = btns(a);
        if (b.up.contains(tx, ty)) {
            if (canUp_) ++scroll_;
            return true;
        }
        if (b.down.contains(tx, ty)) {
            if (scroll_ > 0) --scroll_;
            return true;
        }
        if (b.write.contains(tx, ty)) {
            if (msg::sending()) {
                note("Wait: a message is still being sent");
            } else {
                typing_ = Typing::Message;
                kb_.open("Message to the channel", "", 150);
            }
            return true;
        }
        if (b.setup.contains(tx, ty)) {
            setup_ = true;
            return true;
        }
        return false;
    }

    bool buttons(uint8_t fired) override {
        if (typing_ != Typing::None) {  // the keyboard drives itself with the joystick
            if (fired & hal::BtnUp) kb_.moveSelection(-1);
            if (fired & hal::BtnDown) kb_.moveSelection(+1);
            if (fired & hal::BtnOk) {
                const Keyboard::Result r = kb_.activate();
                if (r == Keyboard::Result::Done || r == Keyboard::Result::Cancel) finishTyping(r);
            }
            if (fired & hal::BtnBack) finishTyping(Keyboard::Result::Cancel);
            return true;
        }
        if (setup_ && (fired & hal::BtnBack)) {
            setup_ = false;
            return true;
        }
        return false;
    }

    bool back() override {
        if (typing_ != Typing::None) {
            finishTyping(Keyboard::Result::Cancel);
            return true;
        }
        if (setup_) {
            setup_ = false;
            return true;
        }
        return false;
    }
    bool subView() const override { return setup_ || typing_ != Typing::None; }

private:
    enum class Typing : uint8_t { None, Message, Name, Channel, Key };

    struct Btns { Rect up, down, write, setup; };
    static Btns btns(const Rect& a) {
        const int16_t m = 8, gap = 6, bh = 40, arrow = 40;
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        const int16_t wide = static_cast<int16_t>((a.w - 2 * m - 2 * arrow - 3 * gap) / 2);
        Btns b;
        b.up = {static_cast<int16_t>(a.x + m), y, arrow, bh};
        b.down = {static_cast<int16_t>(a.x + m + arrow + gap), y, arrow, bh};
        b.write = {static_cast<int16_t>(a.x + m + 2 * (arrow + gap)), y, wide, bh};
        b.setup = {static_cast<int16_t>(a.x + m + 2 * (arrow + gap) + wide + gap), y, wide, bh};
        return b;
    }
    static Rect listArea(const Rect& a) {
        return {static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 50), static_cast<int16_t>(a.w - 24),
                static_cast<int16_t>(a.h - 50 - 52)};
    }

    void drawMessage(Gfx& g, const msg::Message& m, int16_t x, int16_t y, int16_t bw, const char* starts[],
                     const int lens[], int lines) {
        char head[64], state[40];
        uint16_t stateColor = theme::kTextDim;
        const bool mine = m.state != msg::State::Received;
        if (!mine) {
            snprintf(head, sizeof(head), "%s  %s", m.name[0] ? m.name : "?", m.time);
            snprintf(state, sizeof(state), "%d dBm", m.rssi);
        } else {
            snprintf(head, sizeof(head), "me  %s", m.time);
            switch (m.state) {
            case msg::State::Delivered:
                stateColor = theme::kAccent;
                if (m.acks > 1) snprintf(state, sizeof(state), "delivered x%u  %d dBm", m.acks, m.rssi);
                else snprintf(state, sizeof(state), "delivered  %d dBm", m.rssi);
                break;
            case msg::State::NoReply:
                stateColor = theme::kWarning;
                strlcpy(state, "no reply", sizeof(state));
                break;
            case msg::State::DutyCycle:
                stateColor = theme::kWarning;
                snprintf(state, sizeof(state), "no airtime: wait %lu min",
                         static_cast<unsigned long>((m.waitMs + 59999) / 60000));
                break;
            case msg::State::Failed:
                stateColor = theme::kError;
                strlcpy(state, "not sent", sizeof(state));
                break;
            case msg::State::Waiting:
                strlcpy(state, "sent, waiting...", sizeof(state));
                break;
            default:
                strlcpy(state, "sending...", sizeof(state));
                break;
            }
        }
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(stateColor);
        g.drawString(state, static_cast<int16_t>(x + bw), y);
        const int16_t sw = static_cast<int16_t>(g.textWidth(state) + 8);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, head, x, y, static_cast<int16_t>(bw - sw));
        g.setTextColor(mine ? theme::kAccent : theme::kText);
        char line[160];
        for (int i = 0; i < lines; ++i) {
            const int n = lens[i] < static_cast<int>(sizeof(line)) - 1 ? lens[i] : static_cast<int>(sizeof(line)) - 1;
            memcpy(line, starts[i], n);
            line[n] = '\0';
            g.drawString(line, x, static_cast<int16_t>(y + kLineH * (1 + i)));
        }
    }

    // ---- Setup: name, channel, key, frequency ----
    static Rect setupRow(const Rect& a, int i) {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 6 + 42 * i), static_cast<int16_t>(a.w - 16), 38};
    }

    void drawSetup(Gfx& g, const Rect& a) {
        const msg::Settings& s = msg::settings();
        const char* labels[4] = {"Your name", "Channel", "Key", "Frequency"};
        char values[4][40];
        strlcpy(values[0], s.name, sizeof(values[0]));
        strlcpy(values[1], s.channel, sizeof(values[1]));
        strlcpy(values[2], s.key[0] ? "set (hidden)" : "none - the channel name only", sizeof(values[2]));
        snprintf(values[3], sizeof(values[3]), "%.3f MHz (tap to change)", msg::freqAt(s.freqIdx) / 1000000.0);
        for (int i = 0; i < 4; ++i) {
            const Rect r = setupRow(a, i);
            g.drawRoundRect(r.x, r.y, r.w, r.h, 4, theme::kSeparator);
            draw::addControl(r);
            g.setFont(theme::kFontSmall);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kTextDim);
            g.drawString(labels[i], static_cast<int16_t>(r.x + 6), static_cast<int16_t>(r.y + 3));
            g.setTextColor(theme::kAccent);
            draw::fitted(g, values[i], static_cast<int16_t>(r.x + 6), static_cast<int16_t>(r.y + 20),
                         static_cast<int16_t>(r.w - 12));
        }
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, "Units read each other with the same channel, key and frequency. Messages are encrypted "
                         "with the key; SF9, 14 dBm, 1 % airtime per hour.",
                      static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 6 + 42 * 4 + 4),
                      static_cast<int16_t>(a.w - 24), kLineH);
    }

    bool tapSetup(int16_t tx, int16_t ty, const Rect& a) {
        const msg::Settings& s = msg::settings();
        if (setupRow(a, 0).contains(tx, ty)) {
            typing_ = Typing::Name;
            kb_.open("Your name on the channel", s.name, 15);
        } else if (setupRow(a, 1).contains(tx, ty)) {
            typing_ = Typing::Channel;
            kb_.open("Channel name", s.channel, 15);
        } else if (setupRow(a, 2).contains(tx, ty)) {
            typing_ = Typing::Key;
            kb_.open("Channel key (empty = none)", s.key, 32, true);
        } else if (setupRow(a, 3).contains(tx, ty)) {
            msg::setFreqIdx((s.freqIdx + 1) % msg::freqCount());
        } else {
            return false;
        }
        return true;
    }

    void finishTyping(Keyboard::Result r) {
        const Typing t = typing_;
        typing_ = Typing::None;
        if (r != Keyboard::Result::Done) return;
        const msg::Settings& s = msg::settings();
        switch (t) {
        case Typing::Message:
            if (kb_.length() > 0 && !msg::send(kb_.text())) note("Not sent: a message is still being sent");
            scroll_ = 0;
            break;
        case Typing::Name:
            if (kb_.length() > 0) msg::setName(kb_.text());
            break;
        case Typing::Channel:
            if (kb_.length() > 0) {
                char key[33];
                strlcpy(key, s.key, sizeof(key));
                msg::setChannel(kb_.text(), key);
            }
            break;
        case Typing::Key: {
            char chan[16];
            strlcpy(chan, s.channel, sizeof(chan));
            msg::setChannel(chan, kb_.text());
            break;
        }
        default:
            break;
        }
    }

    void note(const char* text) {
        strlcpy(note_, text, sizeof(note_));
        noteAt_ = millis();
    }

    Keyboard kb_;
    Typing typing_ = Typing::None;
    bool setup_ = false;
    int scroll_ = 0;          // messages hidden below (0 = the newest is at the bottom)
    bool canUp_ = false;      // older messages are above the top of the list
    uint32_t seenChanges_ = 0;
    int seenCount_ = 0;
    uint32_t lastDrawMs_ = 0;
    uint32_t noteAt_ = 0;
    char note_[48] = "";
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraMessagingScreen;
MANTIS_SCREEN(LoraMessagingScreen)

#endif  // MANTIS_HAS_DISPLAY
