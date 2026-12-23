// Mantis - screen "Beacon": the LoRa test Beacon (the lorabeacon tool; the SX1262 is on the C5, driven over the
// link). Open it on two units on the same Messaging channel and SF: Send on one makes it send a beacon at the
// interval set; the other lists every unit it hears - how many beacons arrived of those sent, the signal,
// how long ago, the distance when the sender shares its position - and Rec writes each beacon heard, with
// where it was heard, to a CSV in /mantis/lora. A tap on a unit opens its figures; Setup sets the SF, the
// power, the interval and whether the position goes out. Own devices only (see docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/lorabeacon/lorabeacon.h"
#include "tools/loramsg/loramsg.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

namespace bc = ::mantis::lorabeacon;
namespace msg = ::mantis::messaging;

constexpr int16_t kRowH = 36;
constexpr int16_t kSetH = 30;

void distText(int32_t m, char* out, size_t n) {
    if (m < 1000) snprintf(out, n, "%ld m", static_cast<long>(m));
    else if (m < 10000) snprintf(out, n, "%.2f km", m / 1000.0);
    else snprintf(out, n, "%.1f km", m / 1000.0);
}

void ageText(uint32_t ms, char* out, size_t n) {
    const uint32_t s = (millis() - ms) / 1000;
    if (s < 60) snprintf(out, n, "%lus", static_cast<unsigned long>(s));
    else if (s < 3600) snprintf(out, n, "%lum", static_cast<unsigned long>(s / 60));
    else snprintf(out, n, "%luh", static_cast<unsigned long>(s / 3600));
}

void senderLabel(const bc::Sender& s, char* out, size_t n) {
    if (s.name[0]) snprintf(out, n, "%s", s.name);
    else snprintf(out, n, "%08lX", static_cast<unsigned long>(s.id));
}

class LoraBeaconScreen : public Screen {
public:
    const char* title() const override { return "Beacon"; }
    const char* subtitle() const override { return "Test beacon, one way"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 152; }

    void enter() override {
        sub_ = Sub::None;
        message_[0] = '\0';
        bc::start();
    }
    void leave() override { bc::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (message_[0] && now - messageAt_ > 3000) message_[0] = '\0';
        if (bc::changes() != seen_ || now - lastDrawMs_ >= 1000) {  // the countdown and the ages move on their own
            seen_ = bc::changes();
            lastDrawMs_ = now;
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        switch (sub_) {
        case Sub::Setup: drawSetup(g, a); return;
        case Sub::Detail: drawDetail(g, a); return;
        default: drawMain(g, a); return;
        }
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (sub_ == Sub::Setup) return tapSetup(tx, ty, a);
        if (sub_ == Sub::Detail) return false;
        const Btns b = btns(a);
        if (b.setup.contains(tx, ty)) {
            sub_ = Sub::Setup;
            return true;
        }
        if (b.rec.contains(tx, ty)) {
            if (bc::recording()) {
                const char* f = strrchr(bc::recPath(), '/');
                snprintf(message_, sizeof(message_), "Saved %s", f ? f + 1 : bc::recPath());
                bc::stopRec();
            } else if (!bc::startRec()) {
                strlcpy(message_, "No SD card", sizeof(message_));
            }
            messageAt_ = millis();
            return true;
        }
        if (b.send.contains(tx, ty)) {
            bc::setSending(!bc::sending());
            return true;
        }
        for (int r = 0; r < bc::senderCount() && r < kRows; ++r) {
            const Rect rr = {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(listY(a) + r * kRowH),
                             static_cast<int16_t>(a.w - 16), kRowH};
            if (rr.contains(tx, ty)) {
                detailId_ = bc::sender(r).id;
                sub_ = Sub::Detail;
                return true;
            }
        }
        return false;
    }

    bool back() override {
        if (sub_ == Sub::None) return false;
        sub_ = Sub::None;
        return true;
    }
    bool subView() const override { return sub_ != Sub::None; }

private:
    enum class Sub : uint8_t { None, Setup, Detail };
    static constexpr int kRows = 3;

    struct Btns { Rect setup, rec, send; };
    static Btns btns(const Rect& a) {
        const int16_t m = 8, gap = 6, bh = 40, small = 66;
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        Btns b;
        b.setup = {static_cast<int16_t>(a.x + m), y, small, bh};
        b.rec = {static_cast<int16_t>(a.x + m + small + gap), y, small, bh};
        b.send = {static_cast<int16_t>(a.x + m + 2 * (small + gap)), y,
                  static_cast<int16_t>(a.w - 2 * m - 2 * (small + gap)), bh};
        return b;
    }
    static int16_t listY(const Rect& a) { return static_cast<int16_t>(a.y + 90); }

    // ---- main ----

    void drawMain(Gfx& g, const Rect& a) {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 24);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        const msg::Settings& s = msg::settings();
        char buf[72], val[40];

        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        snprintf(buf, sizeof(buf), "#%s  SF%u", s.channel, bc::sf());
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 4), static_cast<int16_t>(bw - 90));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        snprintf(buf, sizeof(buf), "%.3f MHz", msg::freqAt(s.freqIdx) / 1e6);
        g.drawString(buf, rx, static_cast<int16_t>(a.y + 6));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (!bc::radioUp()) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Starting the radio...", sizeof(buf));
        } else if (bc::sending()) {
            g.setTextColor(theme::kText);
            snprintf(buf, sizeof(buf), "Sending every %lu s, next in %lu s",
                     static_cast<unsigned long>(bc::intervalMs() / 1000),
                     static_cast<unsigned long>((bc::nextInMs() + 999) / 1000));
        } else {
            g.setTextColor(theme::kTextDim);
            strlcpy(buf, "Listening for beacons", sizeof(buf));
        }
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 26), bw);
        g.drawFastHLine(x, static_cast<int16_t>(a.y + 44), bw, theme::kSeparator);

        // What this unit sends.
        int16_t y = static_cast<int16_t>(a.y + 50);
        g.setTextColor(theme::kTextDim);
        g.drawString("Sent", x, y);
        if (bc::sending() || bc::sentCount() || bc::notSent())
            snprintf(val, sizeof(val), "%lu, #%u, %d dBm", static_cast<unsigned long>(bc::sentCount()), bc::seq(),
                     bc::effectiveDbm());
        else
            snprintf(val, sizeof(val), "none, %d dBm", bc::effectiveDbm());
        g.setTextColor(bc::sending() ? theme::kAccent : theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(val, rx, y);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        y = static_cast<int16_t>(y + 19);
        g.setTextColor(theme::kTextDim);
        if (bc::senderCount() == 0) {
            draw::wrapped(g, "No beacons heard. Open the Beacon on another unit, same channel, frequency and SF, "
                             "and press Send there.",
                          x, y, bw, 16);
        } else {
            snprintf(buf, sizeof(buf), "Heard from %d unit%s", bc::senderCount(), bc::senderCount() == 1 ? "" : "s");
            g.drawString(buf, x, y);
            drawSenders(g, a);
        }

        g.setTextDatum(lgfx::textdatum_t::top_left);
        const int16_t ly = static_cast<int16_t>(a.y + a.h - 66);
        if (message_[0]) {
            g.setTextColor(theme::kAccent);
            draw::fitted(g, message_, x, ly, bw);
        } else if (bc::recording()) {
            const char* f = strrchr(bc::recPath(), '/');
            snprintf(buf, sizeof(buf), "REC %lu  %s", static_cast<unsigned long>(bc::recRows()), f ? f + 1 : "");
            g.setTextColor(theme::kError);
            draw::fitted(g, buf, x, ly, bw);
        }

        const Btns b = btns(a);
        draw::button(g, b.setup, "Setup", true);
        draw::button(g, b.rec, bc::recording() ? "Stop" : "Rec", true);
        draw::button(g, b.send, bc::sending() ? "Stop TX" : "Send", bc::radioUp() || bc::sending());
    }

    void drawSenders(Gfx& g, const Rect& a) {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        const int16_t w = static_cast<int16_t>(a.w - 24);
        char buf[72], age[8], dist[16];
        for (int r = 0; r < bc::senderCount() && r < kRows; ++r) {
            const bc::Sender& s = bc::sender(r);
            const int16_t y = static_cast<int16_t>(listY(a) + r * kRowH);
            draw::addControl({static_cast<int16_t>(a.x + 8), y, static_cast<int16_t>(a.w - 16), kRowH});
            g.setFont(theme::kFontSmall);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.setTextColor(theme::kText);
            snprintf(buf, sizeof(buf), "%d dBm  SNR %d", s.lastRssi, s.lastSnr);
            g.drawString(buf, rx, static_cast<int16_t>(y + 2));
            const int16_t sw = static_cast<int16_t>(g.textWidth(buf) + 8);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kAccent);
            senderLabel(s, buf, sizeof(buf));
            draw::fitted(g, buf, x, static_cast<int16_t>(y + 2), static_cast<int16_t>(w - sw));
            ageText(s.lastMs, age, sizeof(age));
            int k = snprintf(buf, sizeof(buf), "%lu of %lu, %lu missed, %s ago", static_cast<unsigned long>(s.got),
                             static_cast<unsigned long>(s.expected()), static_cast<unsigned long>(s.missed()), age);
            if (s.distM >= 0 && k > 0 && k < static_cast<int>(sizeof(buf))) {
                distText(s.distM, dist, sizeof(dist));
                snprintf(buf + k, sizeof(buf) - static_cast<size_t>(k), ", %s", dist);
            }
            g.setTextColor(s.missed() ? theme::kWarning : theme::kTextDim);
            draw::fitted(g, buf, x, static_cast<int16_t>(y + 18), w);
            g.drawFastHLine(static_cast<int16_t>(a.x + 8), static_cast<int16_t>(y + kRowH - 1),
                            static_cast<int16_t>(a.w - 16), theme::kSeparator);
        }
    }

    // ---- a sender ----

    void drawDetail(Gfx& g, const Rect& a) {
        const bc::Sender* s = bc::findSender(detailId_);
        if (s == nullptr) {
            sub_ = Sub::None;
            return;
        }
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        char buf[48];
        int16_t y = static_cast<int16_t>(a.y + 4);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        senderLabel(*s, buf, sizeof(buf));
        draw::fitted(g, buf, x, y, static_cast<int16_t>(a.w - 24));
        y = static_cast<int16_t>(y + 26);
        g.setFont(theme::kFontSmall);
        auto row = [&](const char* label, const char* value, uint16_t color) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(label, x, y);
            g.setTextColor(color);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(value, rx, y);
            y = static_cast<int16_t>(y + 18);
        };
        snprintf(buf, sizeof(buf), "%08lX", static_cast<unsigned long>(s->id));
        row("Id", buf, theme::kText);
        snprintf(buf, sizeof(buf), "%lu of %lu (#%u to #%u)", static_cast<unsigned long>(s->got),
                 static_cast<unsigned long>(s->expected()), s->firstSeq, s->lastSeq);
        row("Received", buf, theme::kText);
        const uint32_t exp = s->expected();
        snprintf(buf, sizeof(buf), "%lu (%lu%%)", static_cast<unsigned long>(s->missed()),
                 static_cast<unsigned long>(exp ? s->missed() * 100 / exp : 0));
        row("Missed", buf, s->missed() ? theme::kWarning : theme::kText);
        snprintf(buf, sizeof(buf), "%d dBm, SNR %d", s->lastRssi, s->lastSnr);
        row("Last signal", buf, theme::kText);
        snprintf(buf, sizeof(buf), "%d/%ld/%d dBm", s->minRssi,
                 static_cast<long>(s->got ? s->rssiSum / static_cast<int32_t>(s->got) : 0), s->maxRssi);
        row("Min/avg/max", buf, theme::kText);
        snprintf(buf, sizeof(buf), "%d dBm, SF%u, every %u s", s->dbm, s->sf, s->intervalS);
        row("Sent with", buf, theme::kText);
        if (s->distM >= 0) distText(s->distM, buf, sizeof(buf));
        else strlcpy(buf, s->hasPos ? "no fix here" : "position not shared", sizeof(buf));
        row("Distance", buf, s->distM >= 0 ? theme::kAccent : theme::kTextDim);
        char age[8];
        ageText(s->lastMs, age, sizeof(age));
        snprintf(buf, sizeof(buf), "%s ago", age);
        row("Last heard", buf, theme::kText);
        if (s->restarts) {
            snprintf(buf, sizeof(buf), "%u", s->restarts);
            row("Restarted", buf, theme::kWarning);
        }
    }

    // ---- setup ----

    void drawSetup(Gfx& g, const Rect& a) {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        const int16_t bw = static_cast<int16_t>(a.w - 24);
        const bool locked = bc::sending();
        char buf[96];
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Beacon settings", x, static_cast<int16_t>(a.y + 4));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString(locked ? "Stop sending to change them" : "Tap a line to change it", x,
                     static_cast<int16_t>(a.y + 26));
        for (int i = 0; i < 4; ++i) {
            const Rect r = setRow(a, i);
            const char* label = "";
            switch (i) {
            case 0:
                label = "Spreading factor";
                snprintf(buf, sizeof(buf), "SF%u", bc::sf());
                break;
            case 1:
                label = "Power";
                if (bc::effectiveDbm() < bc::dbm())
                    snprintf(buf, sizeof(buf), "%d dBm (%d here)", bc::dbm(), bc::effectiveDbm());
                else
                    snprintf(buf, sizeof(buf), "%d dBm", bc::dbm());
                break;
            case 2:
                label = "Every";
                if (bc::everyS() == 0)
                    snprintf(buf, sizeof(buf), "auto, %lu s", static_cast<unsigned long>(bc::intervalMs() / 1000));
                else if (bc::intervalMs() / 1000 > bc::everyS())
                    snprintf(buf, sizeof(buf), "%u s (%lu s here)", bc::everyS(),
                             static_cast<unsigned long>(bc::intervalMs() / 1000));
                else
                    snprintf(buf, sizeof(buf), "%u s", bc::everyS());
                break;
            default:
                label = "Send my position";
                strlcpy(buf, bc::sharePos() ? "yes" : "no", sizeof(buf));
                break;
            }
            const bool en = i == 3 || !locked;
            if (en) draw::addControl(r);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(label, x, static_cast<int16_t>(r.y + 8));
            g.setTextColor(en ? theme::kText : theme::kTextFaint);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(buf, rx, static_cast<int16_t>(r.y + 8));
            g.drawFastHLine(r.x, static_cast<int16_t>(r.y + r.h - 1), r.w, theme::kSeparator);
        }
        const msg::Settings& s = msg::settings();
        snprintf(buf, sizeof(buf), "Channel #%s on %.3f MHz, as set in Messaging; the units need the same SF.",
                 s.channel, msg::freqAt(s.freqIdx) / 1e6);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        const int16_t y2 = draw::wrapped(g, buf, x, static_cast<int16_t>(setRow(a, 4).y + 6), bw, 16);
        draw::wrapped(g, "The position goes out only with a GPS fix, never from inside an exclusion zone.", x,
                      static_cast<int16_t>(y2 + 4), bw, 16);
    }

    static Rect setRow(const Rect& a, int i) {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 46 + i * kSetH),
                static_cast<int16_t>(a.w - 16), kSetH};
    }

    bool tapSetup(int16_t tx, int16_t ty, const Rect& a) {
        for (int i = 0; i < 4; ++i) {
            if (!setRow(a, i).contains(tx, ty)) continue;
            switch (i) {
            case 0: bc::setSf(bc::sf() >= 12 ? 7 : static_cast<uint8_t>(bc::sf() + 1)); break;
            case 1: bc::cycleDbm(); break;
            case 2: bc::cycleEvery(); break;
            default: bc::setSharePos(!bc::sharePos()); break;
            }
            return true;
        }
        return false;
    }

    Sub sub_ = Sub::None;
    uint32_t detailId_ = 0;
    uint32_t seen_ = 0, lastDrawMs_ = 0, messageAt_ = 0;
    char message_[48] = "";
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraBeaconScreen;
MANTIS_SCREEN(LoraBeaconScreen)

#endif  // MANTIS_HAS_DISPLAY
