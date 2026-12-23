// Mantis - screen "Range test": ping and echo between Mantis units over LoRa, a field tool (the lorarange
// tool; the SX1262 is on the C5, driven over the link). Open it on both units: each answers the other's
// pings. On the unit you carry, Start sends a ping at the spacing the band's duty cycle allows for the SF;
// the screen shows the last outcome, how the other unit hears you and how you hear it, the share of
// replies, the distance from the start point (GPS) and a bar per ping (the signal of the reply, red when
// lost); each ping is a row of a CSV in /mantis/lora. SF is set here and must match on both units; the
// frequency and the channel are the Messaging ones. Fifth of the LoRa tools (see docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/lorarange/lorarange.h"
#include "tools/loramsg/loramsg.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

namespace rt = ::mantis::rangetest;
namespace msg = ::mantis::messaging;

// "340 m", "1.24 km", "12.5 km".
void distText(int32_t m, char* out, size_t n) {
    if (m < 1000) snprintf(out, n, "%ld m", static_cast<long>(m));
    else if (m < 10000) snprintf(out, n, "%.2f km", m / 1000.0);
    else snprintf(out, n, "%.1f km", m / 1000.0);
}

class LoraRangeScreen : public Screen {
public:
    const char* title() const override { return "Range test"; }
    const char* subtitle() const override { return "RSSI/SNR vs distance"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 155; }

    void enter() override { rt::start(); }
    void leave() override { rt::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (rt::changes() != seen_ || now - lastDrawMs_ >= 1000) {  // the countdown and the GPS move on their own
            seen_ = rt::changes();
            lastDrawMs_ = now;
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 24);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        const msg::Settings& s = msg::settings();
        char buf[64];

        // Header: channel, SF, frequency; then what this unit is doing.
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        snprintf(buf, sizeof(buf), "#%s  SF%u", s.channel, rt::sf());
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 4), static_cast<int16_t>(bw - 90));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        snprintf(buf, sizeof(buf), "%.3f MHz", msg::freqAt(s.freqIdx) / 1000000.0);
        g.drawString(buf, rx, static_cast<int16_t>(a.y + 6));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (!msg::radioUp()) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Starting the radio...", sizeof(buf));
        } else if (rt::pinging()) {
            g.setTextColor(theme::kText);
            snprintf(buf, sizeof(buf), "Ping every %lu s, next in %lu s", static_cast<unsigned long>(rt::intervalMs() / 1000),
                     static_cast<unsigned long>((rt::nextInMs() + 999) / 1000));
        } else {
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "Answering pings. Interval %lu s", static_cast<unsigned long>(rt::intervalMs() / 1000));
        }
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 26), bw);
        g.drawFastHLine(x, static_cast<int16_t>(a.y + 44), bw, theme::kSeparator);

        int16_t y = static_cast<int16_t>(a.y + 50);
        auto row = [&](const char* label, const char* value, uint16_t color) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(label, x, y);
            g.setTextColor(color);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(value, rx, y);
            y = static_cast<int16_t>(y + 19);
        };

        const int n = rt::historyCount();
        if (n > 0) {
            // The last settled ping (the newest may still be waiting for its pong).
            int li = n - 1;
            if (rt::history(li).result == rt::Result::Pending && li > 0) --li;
            const rt::Ping& p = rt::history(li);
            uint16_t c = theme::kTextDim;
            if (p.result == rt::Result::Ok) {
                snprintf(buf, sizeof(buf), "#%u ok, %lu ms", p.seq, static_cast<unsigned long>(p.replyMs));
                c = theme::kAccent;
            } else {
                snprintf(buf, sizeof(buf), "#%u %s", p.seq, rt::resultText(p.result));
                if (p.result != rt::Result::Pending) c = theme::kWarning;
            }
            row("Last ping", buf, c);
            if (p.result == rt::Result::Ok) {
                snprintf(buf, sizeof(buf), "%d dBm  SNR %d", p.rssiUp, p.snrUp);
                row("They hear you", buf, theme::kText);
                snprintf(buf, sizeof(buf), "%d dBm  SNR %d", p.rssiDown, p.snrDown);
                row("You hear them", buf, theme::kText);
            } else {
                row("They hear you", "-", theme::kTextDim);
                row("You hear them", "-", theme::kTextDim);
            }
            const unsigned sent = rt::sent(), ok = rt::replied();
            snprintf(buf, sizeof(buf), "%u of %u (%u%%)", ok, sent, sent ? ok * 100 / sent : 0);
            row("Replies", buf, theme::kText);
        } else if (rt::pinging()) {
            g.setTextColor(theme::kTextDim);
            g.drawString("First ping...", x, y);
            y = static_cast<int16_t>(y + 4 * 19);
        } else {
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "Open it on both units, same channel, frequency and SF. Start on the one you carry: "
                             "the other answers.",
                          x, y, bw, 16);
            y = static_cast<int16_t>(y + 4 * 19);
        }
        // The distance: between the two units when the last answer carried the other's position (both had
        // a fix), else from the start point.
        int32_t d = -1;
        bool units = false;
        for (int i = n - 1; i >= 0 && i >= n - 2; --i) {
            const rt::Ping& p = rt::history(i);
            if (p.result == rt::Result::Ok && p.betweenUnits) {
                d = p.distM;
                units = true;
                break;
            }
        }
        if (!units) d = rt::distanceM();
        char dist[20];
        if (d >= 0) {
            distText(d, dist, sizeof(dist));
            snprintf(buf, sizeof(buf), units ? "%s between units" : "%s from start", dist);
        } else {
            strlcpy(buf, rt::pinging() ? "no GPS fix" : "-", sizeof(buf));
        }
        row("Distance", buf, d >= 0 ? (units ? theme::kAccent : theme::kText) : theme::kTextDim);

        // A bar per ping, oldest left: height = the reply's signal (-130..-40 dBm), red = no reply.
        const Rect graph = {x, static_cast<int16_t>(a.y + 148), bw, 36};
        g.drawRect(graph.x, graph.y, graph.w, graph.h, theme::kSeparator);
        const int bars = n < rt::kHistory ? n : rt::kHistory;
        const int16_t barW = static_cast<int16_t>(graph.w / rt::kHistory);
        for (int i = 0; i < bars; ++i) {
            const rt::Ping& p = rt::history(n - bars + i);
            const int16_t bx = static_cast<int16_t>(graph.x + 1 + i * barW);
            if (p.result == rt::Result::Ok) {
                int v = p.rssiDown + 130;
                if (v < 2) v = 2;
                if (v > 90) v = 90;
                const int16_t h = static_cast<int16_t>((graph.h - 2) * v / 90);
                g.fillRect(bx, static_cast<int16_t>(graph.y + graph.h - 1 - h), static_cast<int16_t>(barW - 1), h, theme::kAccent);
            } else if (p.result != rt::Result::Pending) {
                g.fillRect(bx, static_cast<int16_t>(graph.y + graph.h - 5), static_cast<int16_t>(barW - 1), 4, theme::kError);
            }
        }

        // The other side: pings heard from other units (answered).
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (rt::heard() > 0) {
            g.setTextColor(theme::kText);
            snprintf(buf, sizeof(buf), "Answered %u, last %d dBm SNR %d", rt::heard(), rt::heardRssi(), rt::heardSnr());
        } else {
            g.setTextColor(theme::kTextDim);
            strlcpy(buf, "No pings heard from other units", sizeof(buf));
        }
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 188), bw);
        if (rt::pinging() && rt::logPath()[0]) {
            const char* name = strrchr(rt::logPath(), '/');
            snprintf(buf, sizeof(buf), "Log: %s", name ? name + 1 : rt::logPath());
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 206), bw);
        }

        const Btns b = btns(a);
        snprintf(buf, sizeof(buf), "SF%u", rt::sf());
        draw::button(g, b.sf, buf, !rt::pinging());
        draw::button(g, b.start, rt::pinging() ? "Stop" : "Start", msg::radioUp() || rt::pinging());
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        const Btns b = btns(a);
        if (b.start.contains(tx, ty)) {
            rt::setPinging(!rt::pinging());
            return true;
        }
        if (b.sf.contains(tx, ty) && !rt::pinging()) {
            const uint8_t next = rt::sf() >= 12 ? 7 : static_cast<uint8_t>(rt::sf() + 1);
            rt::setSf(next);
            return true;
        }
        return false;
    }

private:
    struct Btns { Rect sf, start; };
    static Btns btns(const Rect& a) {
        const int16_t m = 8, gap = 6, bh = 40;
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        const int16_t sfW = 70;
        Btns b;
        b.sf = {static_cast<int16_t>(a.x + m), y, sfW, bh};
        b.start = {static_cast<int16_t>(a.x + m + sfW + gap), y, static_cast<int16_t>(a.w - 2 * m - sfW - gap), bh};
        return b;
    }

    uint32_t seen_ = 0;
    uint32_t lastDrawMs_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraRangeScreen;
MANTIS_SCREEN(LoraRangeScreen)

#endif  // MANTIS_HAS_DISPLAY
