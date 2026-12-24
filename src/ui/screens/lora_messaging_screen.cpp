// Mantis - screen "Messaging": short text between Mantis units over LoRa, on a private encrypted channel
// (the loramsg tool; the SX1262 is on the C5, driven over the link). The chat shows the messages as cards,
// newest at the bottom (the shared chat look, ui/chat.h): ours with their state (sending, delivered with
// the signal of the reply, no reply, no airtime left), the others' with the sender's name and signal. The
// compose bar opens the keyboard; the sliders button opens Setup - this unit's name, the channel, its key and
// the frequency - units read each other with the same three. While the screen is open the receive runs;
// leaving stops it. Fourth of the LoRa tools (see docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/loramsg/loramsg.h"
#include "ui/chat.h"
#include "ui/draw.h"
#include "ui/keyboard.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

namespace msg = ::mantis::messaging;

constexpr int16_t kLineH = 16;  // the small font's line pitch
class LoraMessagingScreen : public Screen {
public:
    const char* title() const override { return "Messaging"; }
    const char* subtitle() const override { return "Mantis to Mantis text"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 150; }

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
        const msg::Settings& s = msg::settings();
        char title[24], sub[64];
        snprintf(title, sizeof(title), "#%s", s.channel);
        if (note_[0] != '\0') {
            strlcpy(sub, note_, sizeof(sub));
        } else if (!msg::radioUp()) {
            strlcpy(sub, "Starting the radio...", sizeof(sub));
        } else {
            const uint32_t budget = msg::dutyBudgetMs(), used = msg::dutyUsedMs();
            const uint32_t left = budget > used ? budget - used : 0;
            snprintf(sub, sizeof(sub), "%.3f MHz, air %lu s", msg::freqAt(s.freqIdx) / 1000000.0,
                     static_cast<unsigned long>(left / 1000));
        }
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4),
                         static_cast<int16_t>(a.w - 132), title, sub, theme::kAccent);
        // the setup button (sliders) and the scroll arrows
        const Rect su = hdrSetup(a);
        draw::addControl(su);
        g.drawRoundRect(su.x, su.y, su.w, su.h, 5, theme::kAccent);
        draw::icon(g, "system", static_cast<int16_t>(su.x + su.w / 2), static_cast<int16_t>(su.y + su.h / 2), 8, theme::kAccent);

        // The chat, newest at the bottom, as cards (the shared chat look).
        const Rect list = threadArea(a);
        const int n = msg::count();
        canUp_ = false;
        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "No messages yet. Write one: every Mantis on the same channel, key and frequency "
                             "reads it, and answers so you see it delivered.",
                          static_cast<int16_t>(a.x + 12), static_cast<int16_t>(list.y + 8),
                          static_cast<int16_t>(a.w - 24), kLineH);
        } else {
            if (scroll_ > n - 1) scroll_ = n - 1;
            CardCtx ctx;
            canUp_ = chat::drawThread(g, list, n, scroll_, &cardFor, &ctx);
        }
        draw::arrowButton(g, hdrUp(a), true, canUp_);
        draw::arrowButton(g, hdrDown(a), false, scroll_ > 0);
        chat::drawComposer(g, composer(a), msg::sending() ? "Sending..." : "Type a message...", !msg::sending());
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (typing_ != Typing::None) {
            const Keyboard::Result r = kb_.tap(tx, ty, a);
            if (r == Keyboard::Result::None) return false;
            if (r != Keyboard::Result::Changed) finishTyping(r);
            return true;
        }
        if (setup_) return tapSetup(tx, ty, a);
        if (hdrUp(a).contains(tx, ty)) {
            if (canUp_) ++scroll_;
            return true;
        }
        if (hdrDown(a).contains(tx, ty)) {
            if (scroll_ > 0) --scroll_;
            return true;
        }
        if (composer(a).contains(tx, ty)) {
            if (msg::sending()) {
                note("Wait: a message is still being sent");
            } else {
                typing_ = Typing::Message;
                kb_.open("Message to the channel", "", 128);
            }
            return true;
        }
        if (hdrSetup(a).contains(tx, ty)) {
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
            if (fired & hal::BtnBack) kb_.moveLeft();  // along the row; the X (Up from the top row) cancels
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

    Rect hdrSetup(const Rect& a) const { return {static_cast<int16_t>(a.x + a.w - 112), static_cast<int16_t>(a.y + 4), 32, 30}; }
    Rect hdrUp(const Rect& a) const { return {static_cast<int16_t>(a.x + a.w - 76), static_cast<int16_t>(a.y + 4), 32, 30}; }
    Rect hdrDown(const Rect& a) const { return {static_cast<int16_t>(a.x + a.w - 40), static_cast<int16_t>(a.y + 4), 32, 30}; }
    Rect threadArea(const Rect& a) const {
        return {a.x, static_cast<int16_t>(a.y + 40), a.w, static_cast<int16_t>(a.h - 40 - 44)};
    }
    Rect composer(const Rect& a) const {
        return {static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + a.h - 40), static_cast<int16_t>(a.w - 12), 34};
    }

    struct CardCtx {
        char status[4][40];
        int slot = 0;
    };

    static void cardFor(int i, chat::Card& c, void* vctx) {
        CardCtx& t = *static_cast<CardCtx*>(vctx);
        const msg::Message& m = msg::at(i);
        char* state = t.status[t.slot];
        t.slot = (t.slot + 1) % 4;
        const bool mine = m.state != msg::State::Received;
        c.name = mine ? msg::settings().name : (m.name[0] ? m.name : "?");
        c.text = m.text;
        c.time = m.time;
        c.mine = mine;
        c.rssi = m.rssi;
        c.snr = m.snr;
        c.showSignal = !mine;
        if (!mine) return;
        uint16_t colour = 0;
        switch (m.state) {
        case msg::State::Delivered:
            colour = theme::kAccent;
            if (m.acks > 1) snprintf(state, 40, "delivered x%u  %d dBm", m.acks, m.rssi);
            else snprintf(state, 40, "delivered  %d dBm", m.rssi);
            break;
        case msg::State::NoReply:
            colour = theme::kWarning;
            strlcpy(state, "no reply", 40);
            break;
        case msg::State::DutyCycle:
            colour = theme::kWarning;
            snprintf(state, 40, "no airtime: wait %lu min", static_cast<unsigned long>((m.waitMs + 59999) / 60000));
            break;
        case msg::State::Failed:
            colour = theme::kError;
            strlcpy(state, "not sent", 40);
            break;
        case msg::State::Waiting: strlcpy(state, "sent, waiting...", 40); break;
        default: strlcpy(state, "sending...", 40); break;
        }
        c.status = state;
        c.statusColor = colour;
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
