// Mantis - screen "Reticulum": Reticulum on LoRa (the reticulum tool; the SX1262 is on the C5, driven over the
// link). The main page lists the destinations whose announces were heard, most recent first - the name in
// their app data, the application (LXMF, NomadNet...), hops, signal, how long ago and whether the announce
// checked out (destination hash and Ed25519 signature); a tap opens one. Setup sets the LoRa settings of the
// network to listen to and shows the traffic. RNode turns the Mantis into the radio of a computer running
// Reticulum over the USB cable, and shows what the host set and the packets both ways. Ninth of the LoRa
// tools in the menu (see docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "hal/hal.h"
#include "mantis_lora_airtime.h"
#include "mantis_reticulum.h"
#include "tools/reticulum/reticulum.h"
#include "ui/chat.h"
#include "ui/draw.h"
#include "ui/keyboard.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

namespace rtt = ::mantis::reticulumtool;
namespace rt = ::mantis::reticulum;

constexpr int16_t kLineH = 16;
constexpr int16_t kRowH = 36;
constexpr int16_t kSetH = 30;

constexpr uint32_t kBandwidths[] = {7800, 10400, 15600, 20800, 31250, 41700, 62500, 125000, 250000, 500000};
constexpr int kBwN = static_cast<int>(sizeof(kBandwidths) / sizeof(kBandwidths[0]));

void ageText(uint32_t ms, char* out, size_t n) {
    const uint32_t s = (millis() - ms) / 1000;
    if (s < 60) snprintf(out, n, "%lus", static_cast<unsigned long>(s));
    else if (s < 3600) snprintf(out, n, "%lum", static_cast<unsigned long>(s / 60));
    else snprintf(out, n, "%luh", static_cast<unsigned long>(s / 3600));
}

void bwText(uint32_t hz, char* out, size_t n) {
    if (hz % 1000 == 0) snprintf(out, n, "%lu kHz", static_cast<unsigned long>(hz / 1000));
    else snprintf(out, n, "%.2f kHz", hz / 1000.0);
}

void hexOf(const uint8_t* b, size_t n, char* out) {
    for (size_t i = 0; i < n; ++i) snprintf(out + 2 * i, 3, "%02x", b[i]);
}

class LoraReticulumScreen : public Screen {
public:
    const char* title() const override { return "Reticulum"; }
    const char* subtitle() const override { return "Announces, traffic; RNode"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 155; }

    void enter() override {
        sub_ = rtt::rnode().active ? Sub::RNode : Sub::None;
        typing_ = false;
        scroll_ = 0;
        rtt::start();
    }
    void leave() override { rtt::stop(); }

    bool update() override {
        if (typing_) return false;
        const uint32_t now = millis();
        const bool noteOver = noteAt_ && now - noteAt_ > 3000;
        if (rtt::changes() != seen_ || now - lastDrawMs_ >= 2000 || noteOver) {
            if (noteOver) noteAt_ = 0;
            seen_ = rtt::changes();
            lastDrawMs_ = now;
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        if (typing_) {
            kb_.draw(g, a);
            return;
        }
        switch (sub_) {
        case Sub::Detail: drawDetail(g, a); return;
        case Sub::Setup: drawSetup(g, a); return;
        case Sub::Traffic: drawTraffic(g, a); return;
        case Sub::RNode: drawRNode(g, a); return;
        default: drawMain(g, a); return;
        }
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (typing_) {
            const Keyboard::Result r = kb_.tap(tx, ty, a);
            if (r == Keyboard::Result::None) return false;
            if (r != Keyboard::Result::Changed) finishTyping(r);
            return true;
        }
        switch (sub_) {
        case Sub::Detail: return false;
        case Sub::Setup: return tapSetup(tx, ty, a);
        case Sub::Traffic: return tapScroll(tx, ty, a);
        case Sub::RNode: return tapRNode(tx, ty, a);
        default: return tapMain(tx, ty, a);
        }
    }

    bool buttons(uint8_t fired) override {
        if (!typing_) return false;
        if (fired & hal::BtnUp) kb_.moveSelection(-1);
        if (fired & hal::BtnDown) kb_.moveSelection(+1);
        if (fired & hal::BtnOk) {
            const Keyboard::Result r = kb_.activate();
            if (r == Keyboard::Result::Done || r == Keyboard::Result::Cancel) finishTyping(r);
        }
        if (fired & hal::BtnBack) kb_.moveLeft();  // along the row; the X (Up from the top row) cancels
        return true;
    }

    bool back() override {
        if (typing_) {
            finishTyping(Keyboard::Result::Cancel);
            return true;
        }
        switch (sub_) {
        case Sub::None: return false;
        case Sub::Traffic: sub_ = Sub::Setup; break;
        default: sub_ = Sub::None; break;
        }
        scroll_ = 0;
        return true;
    }
    bool subView() const override { return sub_ != Sub::None || typing_; }

private:
    enum class Sub : uint8_t { None, Detail, Setup, Traffic, RNode };

    struct Btns { Rect up, down, a, b; };
    static Btns btns(const Rect& a) {
        const int16_t m = 8, gap = 6, bh = 40, arrow = 40;
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        const int16_t wide = static_cast<int16_t>((a.w - 2 * m - 2 * arrow - 3 * gap) / 2);
        Btns b;
        b.up = {static_cast<int16_t>(a.x + m), y, arrow, bh};
        b.down = {static_cast<int16_t>(a.x + m + arrow + gap), y, arrow, bh};
        b.a = {static_cast<int16_t>(a.x + m + 2 * (arrow + gap)), y, wide, bh};
        b.b = {static_cast<int16_t>(a.x + m + 2 * (arrow + gap) + wide + gap), y, wide, bh};
        return b;
    }
    static Rect wideBtn(const Rect& a) {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + a.h - 46), static_cast<int16_t>(a.w - 16), 40};
    }
    static Rect listArea(const Rect& a) {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 48), static_cast<int16_t>(a.w - 16),
                static_cast<int16_t>(a.h - 48 - 52)};
    }

    // ---- main: the destinations ----

    void drawMain(Gfx& g, const Rect& a) {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 24);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        const rtt::RNode& rn = rtt::rnode();
        const rtt::Params& p = rn.active ? rn.p : rtt::params();
        char buf[72];
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        if (p.freqHz) snprintf(buf, sizeof(buf), "%.3f SF%u", p.freqHz / 1e6, p.sf);
        else strlcpy(buf, "radio off", sizeof(buf));
        g.drawString(buf, rx, static_cast<int16_t>(a.y + 6));
        const int16_t fw = static_cast<int16_t>(g.textWidth(buf) + 8);
        g.setFont(theme::kFontBold);
        g.setTextColor(rn.active ? theme::kWarning : theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        const int pi = rtt::presetIdx();
        draw::fitted(g, rn.active ? "RNode for a computer" : pi >= 0 ? rtt::presetName(pi) : "Custom settings", x,
                     static_cast<int16_t>(a.y + 4), static_cast<int16_t>(bw - fw));
        g.setFont(theme::kFontSmall);
        if (rn.active && !rn.radioOn) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Waiting for the computer to turn the radio on", sizeof(buf));
        } else if (!rtt::radioUp()) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Starting the radio...", sizeof(buf));
        } else {
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "%d destination%s, %lu packet%s", rtt::destCount(),
                     rtt::destCount() == 1 ? "" : "s", static_cast<unsigned long>(rtt::packets()),
                     rtt::packets() == 1 ? "" : "s");
        }
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 26), bw);
        g.drawFastHLine(x, static_cast<int16_t>(a.y + 44), bw, theme::kSeparator);
        drawDests(g, a);
        const Btns b = btns(a);
        draw::arrowButton(g, b.up, true, canUp_);
        draw::arrowButton(g, b.down, false, canDown_);
        draw::button(g, b.a, rn.active ? "RNode on" : "RNode", true);
        draw::button(g, b.b, "Setup", true);
    }

    void drawDests(Gfx& g, const Rect& a) {
        const Rect list = listArea(a);
        const int16_t x = static_cast<int16_t>(list.x + 4);
        const int16_t rx = static_cast<int16_t>(list.x + list.w - 4);
        const int16_t w = static_cast<int16_t>(list.w - 8);
        const int n = rtt::destCount();
        if (scroll_ > (n > 0 ? n - 1 : 0)) scroll_ = n > 0 ? n - 1 : 0;
        if (scroll_ < 0) scroll_ = 0;
        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "Listening for Reticulum announces. Each destination appears here with its name, its "
                             "application and whether its announce checks out.",
                          x, list.y, w, kLineH);
            canUp_ = canDown_ = false;
            return;
        }
        char buf[72], age[8];
        const int vis = list.h / kRowH;
        for (int r = 0; r < vis; ++r) {
            const int i = scroll_ + r;
            if (i >= n) break;
            const rtt::Dest& d = rtt::dest(i);
            const int16_t y = static_cast<int16_t>(list.y + r * kRowH);
            draw::addControl({list.x, y, list.w, kRowH});
            g.setFont(theme::kFontSmall);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.setTextColor(theme::kText);
            if (d.local) strlcpy(buf, "computer", sizeof(buf));
            else snprintf(buf, sizeof(buf), "%d dBm", d.rssi);
            g.drawString(buf, rx, static_cast<int16_t>(y + 2));
            const int16_t sw = static_cast<int16_t>(g.textWidth(buf) + 8);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(d.name[0] ? theme::kAccent : theme::kText);
            rtt::destLabel(d, buf, sizeof(buf));
            draw::fitted(g, buf, x, static_cast<int16_t>(y + 2), static_cast<int16_t>(w - sw));
            ageText(d.lastMs, age, sizeof(age));
            const char* app = rt::appName(d.nameHash);
            snprintf(buf, sizeof(buf), "%s  %u hop%s  %s ago  ", app[0] ? app : "app ?", d.hops, d.hops == 1 ? "" : "s",
                     age);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, buf, x, static_cast<int16_t>(y + 18), w);
            const int16_t cx = static_cast<int16_t>(x + g.textWidth(buf));
            if (cx < rx - 40) {
                g.setTextColor(d.verified ? theme::kAccent : theme::kWarning);
                g.drawString(d.verified ? "signed" : "not verified", cx, static_cast<int16_t>(y + 18));
            }
            g.drawFastHLine(list.x, static_cast<int16_t>(y + kRowH - 1), list.w, theme::kSeparator);
        }
        canUp_ = scroll_ > 0;
        canDown_ = scroll_ + vis < n;
    }

    bool tapMain(int16_t tx, int16_t ty, const Rect& a) {
        const Btns b = btns(a);
        if (b.up.contains(tx, ty)) {
            if (canUp_) --scroll_;
            return true;
        }
        if (b.down.contains(tx, ty)) {
            if (canDown_) ++scroll_;
            return true;
        }
        if (b.a.contains(tx, ty)) {
            if (rtt::rnode().active || rtt::rnodeStart()) sub_ = Sub::RNode;
            else note("The C5 is not connected");
            return true;
        }
        if (b.b.contains(tx, ty)) {
            sub_ = Sub::Setup;
            return true;
        }
        const Rect list = listArea(a);
        for (int r = 0; r < list.h / kRowH; ++r) {
            const int i = scroll_ + r;
            if (i >= rtt::destCount()) break;
            const Rect rr = {list.x, static_cast<int16_t>(list.y + r * kRowH), list.w, kRowH};
            if (rr.contains(tx, ty)) {
                memcpy(detailHash_, rtt::dest(i).hash, sizeof(detailHash_));
                sub_ = Sub::Detail;
                return true;
            }
        }
        return false;
    }

    // ---- a destination ----

    void drawDetail(Gfx& g, const Rect& a) {
        const rtt::Dest* d = rtt::findDest(detailHash_);
        if (d == nullptr) {
            sub_ = Sub::None;
            return;
        }
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        int16_t y = static_cast<int16_t>(a.y + 6);
        char buf[72];
        rtt::destLabel(*d, buf, sizeof(buf));
        chat::avatar(g, static_cast<int16_t>(x + 12), static_cast<int16_t>(y + 10), 12, buf, chat::colorFor(buf));
        g.setFont(theme::kFontBold);
        g.setTextColor(chat::colorFor(buf));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, buf, static_cast<int16_t>(x + 32), static_cast<int16_t>(y + 2), static_cast<int16_t>(a.w - 56));
        y = static_cast<int16_t>(y + 28);
        g.setFont(theme::kFontSmall);
        auto row = [&](const char* label, const char* value, uint16_t color) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(label, x, y);
            g.setTextColor(color);
            const int16_t lw = static_cast<int16_t>(g.textWidth(label) + 10);
            if (g.textWidth(value) > rx - x - lw) {
                draw::fitted(g, value, static_cast<int16_t>(x + lw), y, static_cast<int16_t>(rx - x - lw));
            } else {
                g.setTextDatum(lgfx::textdatum_t::top_right);
                g.drawString(value, rx, y);
            }
            y = static_cast<int16_t>(y + 17);
        };
        // The hashes whole, in two halves: they are what Reticulum shows and asks for.
        auto hashRows = [&](const char* label, const uint8_t* h) {
            hexOf(h, 8, buf);
            row(label, buf, theme::kText);
            hexOf(h + 8, 8, buf);
            row("", buf, theme::kText);
        };
        hashRows("Destination", d->hash);
        hashRows("Identity", d->identity);
        const char* app = rt::appName(d->nameHash);
        if (app[0]) {
            row("Application", app, theme::kText);
        } else {
            hexOf(d->nameHash, 10, buf);
            row("App", buf, theme::kText);
        }
        row("Checks", d->verified ? "hash and signature good" : "FAILED (hash or signature)",
            d->verified ? theme::kAccent : theme::kWarning);
        char age[8];
        ageText(d->lastMs, age, sizeof(age));
        snprintf(buf, sizeof(buf), "%s ago, %u hop%s%s", age, d->hops, d->hops == 1 ? "" : "s",
                 d->viaTransport ? ", via transport" : "");
        row("Heard", buf, theme::kText);
        if (d->local) strlcpy(buf, "announced by the computer", sizeof(buf));
        else snprintf(buf, sizeof(buf), "%d dBm, SNR %d", d->rssi, d->snr);
        row("Signal", buf, theme::kText);
        snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(d->announces));
        row("Announces", buf, theme::kText);
        snprintf(buf, sizeof(buf), "%s, %s", d->ratchet ? "ratchet key" : "no ratchet",
                 d->stamped ? "stamped" : "no stamp");
        row("Extras", buf, theme::kText);
    }

    // ---- setup ----

    static constexpr int kSetupRows = 6;
    static Rect setRow(const Rect& a, int r) {
        return {static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + 42 + r * kSetH), static_cast<int16_t>(a.w - 12),
                static_cast<int16_t>(kSetH - 3)};
    }

    void drawSetup(Gfx& g, const Rect& a) {
        const bool host = rtt::rnode().active;
        const char* sub = noteAt_ ? note_ : host ? "The computer sets the radio in RNode mode" : "Tap a line to change it";
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 24),
                         "Setup", sub, theme::kAccent);
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        const rtt::Params& p = rtt::params();
        char buf[48];
        for (int r = 0; r < kSetupRows; ++r) {
            const Rect rr = setRow(a, r);
            draw::addControl(rr);
            g.fillRoundRect(rr.x, rr.y, rr.w, rr.h, 6, theme::kPanel);
            const char* label = "";
            switch (r) {
            case 0: {
                label = "Preset";
                const int pi = rtt::presetIdx();
                strlcpy(buf, pi >= 0 ? rtt::presetName(pi) : "custom", sizeof(buf));
                break;
            }
            case 1: label = "Frequency"; snprintf(buf, sizeof(buf), "%.3f MHz", p.freqHz / 1e6); break;
            case 2: label = "Bandwidth"; bwText(p.bwHz, buf, sizeof(buf)); break;
            case 3: label = "Spreading factor"; snprintf(buf, sizeof(buf), "SF%u", p.sf); break;
            case 4: label = "Coding rate"; snprintf(buf, sizeof(buf), "4/%u", p.cr); break;
            default:
                label = "Traffic";
                snprintf(buf, sizeof(buf), "%lu packets", static_cast<unsigned long>(rtt::packets()));
                break;
            }
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            g.drawString(label, static_cast<int16_t>(x + 2), static_cast<int16_t>(rr.y + rr.h / 2));
            g.setTextColor(host && r < 5 ? theme::kTextDim : theme::kText);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.drawString(buf, static_cast<int16_t>(rx - 4), static_cast<int16_t>(rr.y + rr.h / 2));
        }
        draw::button(g, wideBtn(a), "Self-test", true);
    }

    bool tapSetup(int16_t tx, int16_t ty, const Rect& a) {
        if (wideBtn(a).contains(tx, ty)) {
            const char* detail = "";
            const bool ok = rtt::selfTest(&detail);
            char msg[72];
            snprintf(msg, sizeof(msg), "Self-test %s%s%s", ok ? "PASS" : "FAIL: ", ok ? "" : detail,
                     ok ? " (hash, signature, name)" : "");
            note(msg);
            return true;
        }
        const bool host = rtt::rnode().active;
        for (int r = 0; r < kSetupRows; ++r) {
            if (!setRow(a, r).contains(tx, ty)) continue;
            if (host && r < 5) {
                note("In RNode mode the computer sets these");
                return true;
            }
            rtt::Params p = rtt::params();
            switch (r) {
            case 0: {
                const int next = (rtt::presetIdx() + 1) % rtt::presetCount();
                p = rtt::preset(next);
                break;
            }
            case 1: {
                char init[16];
                snprintf(init, sizeof(init), "%.3f", p.freqHz / 1e6);
                typing_ = true;
                kb_.open("Frequency in MHz", init, 10);
                return true;
            }
            case 2: {
                int k = 0;
                for (int i = 0; i < kBwN; ++i)
                    if (kBandwidths[i] == p.bwHz) k = i;
                p.bwHz = kBandwidths[(k + 1) % kBwN];
                break;
            }
            case 3: p.sf = p.sf >= 12 ? 5 : p.sf + 1; break;
            case 4: p.cr = p.cr >= 8 ? 5 : p.cr + 1; break;
            default:
                sub_ = Sub::Traffic;
                scroll_ = 0;
                return true;
            }
            rtt::setParams(p);
            return true;
        }
        return false;
    }

    // ---- traffic ----

    void drawTraffic(Gfx& g, const Rect& a) {
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 24),
                         "Traffic", "Every packet, newest first", theme::kAccent);
        const Rect list = {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 40), static_cast<int16_t>(a.w - 16),
                           static_cast<int16_t>(a.h - 40 - 52)};
        const int16_t x = static_cast<int16_t>(list.x + 4);
        const int16_t w = static_cast<int16_t>(list.w - 8);
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        char counts[160];
        snprintf(counts, sizeof(counts), "announce %lu, data %lu, link request %lu, proof %lu",
                 static_cast<unsigned long>(rtt::typeCount(rt::Announce)),
                 static_cast<unsigned long>(rtt::typeCount(rt::Data)),
                 static_cast<unsigned long>(rtt::typeCount(rt::LinkRequest)),
                 static_cast<unsigned long>(rtt::typeCount(rt::Proof)));
        if (rtt::masked()) {
            char one[32];
            snprintf(one, sizeof(one), ", masked %lu", static_cast<unsigned long>(rtt::masked()));
            strlcat(counts, one, sizeof(counts));
        }
        if (rtt::unreadable()) {
            char one[40];
            snprintf(one, sizeof(one), ", not Reticulum %lu", static_cast<unsigned long>(rtt::unreadable()));
            strlcat(counts, one, sizeof(counts));
        }
        if (rtt::logCount() == 0) {
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "No Reticulum packets yet. Each one is counted here by kind and the latest are listed.", x,
                          list.y, w, kLineH);
            canUp_ = canDown_ = false;
        } else {
            g.setTextColor(theme::kText);
            int16_t y = draw::wrapped(g, counts, x, list.y, w, kLineH);
            y = static_cast<int16_t>(y + 4);
            constexpr int16_t kEntryH = 2 * kLineH + 2;
            const int n = rtt::logCount();
            const int vis = (list.y + list.h - y) / kEntryH;
            if (scroll_ > (n > vis ? n - vis : 0)) scroll_ = n > vis ? n - vis : 0;
            if (scroll_ < 0) scroll_ = 0;
            char line[96], age[8];
            for (int r = 0; r < vis; ++r) {
                const int i = n - 1 - scroll_ - r;
                if (i < 0) break;
                const rtt::LogLine& l = rtt::logLine(i);
                const int16_t ey = static_cast<int16_t>(y + r * kEntryH);
                ageText(l.ms, age, sizeof(age));
                if (l.sent)
                    snprintf(line, sizeof(line), "%s  sent for the computer, %u bytes", age, l.len);
                else
                    snprintf(line, sizeof(line), "%s  %u bytes, %u hop%s, %d dBm", age, l.len, l.hops,
                             l.hops == 1 ? "" : "s", l.rssi);
                g.setTextColor(theme::kTextDim);
                draw::fitted(g, line, x, ey, w);
                g.setTextColor((l.flags & 3) == rt::Announce ? theme::kAccent : theme::kText);
                draw::fitted(g, l.text, static_cast<int16_t>(x + 8), static_cast<int16_t>(ey + kLineH),
                             static_cast<int16_t>(w - 8));
            }
            canUp_ = scroll_ > 0;
            canDown_ = scroll_ + vis < n;
        }
        const Btns b = btns(a);
        draw::arrowButton(g, b.up, true, canUp_);
        draw::arrowButton(g, b.down, false, canDown_);
    }

    bool tapScroll(int16_t tx, int16_t ty, const Rect& a) {
        const Btns b = btns(a);
        if (b.up.contains(tx, ty)) {
            if (canUp_) --scroll_;
            return true;
        }
        if (b.down.contains(tx, ty)) {
            if (canDown_) ++scroll_;
            return true;
        }
        return false;
    }

    // ---- RNode ----

    void drawRNode(Gfx& g, const Rect& a) {
        const rtt::RNode& rn = rtt::rnode();
        if (!rn.active) {
            sub_ = Sub::None;
            drawMain(g, a);
            return;
        }
        const char* state = rn.left       ? "The computer closed the port"
                            : rn.radioOn  ? "Radio on, set by the computer"
                            : rn.detected ? "Found by the computer, radio off"
                                          : "Waiting for the computer";
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 24),
                         "RNode", noteAt_ ? note_ : state, rn.radioOn ? theme::kAccent : theme::kWarning);
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        int16_t y = static_cast<int16_t>(a.y + 44);
        char buf[72];
        g.setFont(theme::kFontSmall);
        auto row = [&](const char* label, const char* value) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(label, x, y);
            g.setTextColor(theme::kText);
            const int16_t lw = static_cast<int16_t>(g.textWidth(label) + 10);
            if (g.textWidth(value) > rx - x - lw) {
                draw::fitted(g, value, static_cast<int16_t>(x + lw), y, static_cast<int16_t>(rx - x - lw));
            } else {
                g.setTextDatum(lgfx::textdatum_t::top_right);
                g.drawString(value, rx, y);
            }
            y = static_cast<int16_t>(y + 17);
        };
        if (rn.p.freqHz) {
            snprintf(buf, sizeof(buf), "%.3f MHz", rn.p.freqHz / 1e6);
            row("Frequency", buf);
            char bw[16];
            bwText(rn.p.bwHz, bw, sizeof(bw));
            snprintf(buf, sizeof(buf), "%s  SF%u  CR 4/%u", bw, rn.p.sf, rn.p.cr);
            row("Modulation", buf);
            if (rn.txDbm != 0xFF) {
                const int cap = ::mantis::lora::maxPowerDbmFor(rn.p.freqHz);
                if (rn.txDbm > cap) snprintf(buf, sizeof(buf), "%d dBm (asked %u)", cap, rn.txDbm);
                else snprintf(buf, sizeof(buf), "%u dBm", rn.txDbm);
                row("Power", buf);
            }
        } else {
            row("Radio", "not set yet");
        }
        snprintf(buf, sizeof(buf), "%lu sent, %lu received", static_cast<unsigned long>(rn.toAir),
                 static_cast<unsigned long>(rn.fromAir));
        row("Packets", buf);
        if (rn.refused || rn.queueFull) {
            snprintf(buf, sizeof(buf), "%lu refused, %lu queue full", static_cast<unsigned long>(rn.refused),
                     static_cast<unsigned long>(rn.queueFull));
            row("Not sent", buf);
        }
        if (rn.fromAir) {
            snprintf(buf, sizeof(buf), "%d dBm, SNR %d", rn.lastRssi, rn.lastSnr);
            row("Last heard", buf);
        }
        y = static_cast<int16_t>(y + 4);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, "On the computer, give Reticulum an RNodeInterface on this device's USB serial port. The "
                         "console is silent meanwhile: typing mantis and Enter on it ends the mode.",
                      x, y, static_cast<int16_t>(a.w - 24), kLineH);
        draw::button(g, wideBtn(a), "Stop RNode", true);
    }

    bool tapRNode(int16_t tx, int16_t ty, const Rect& a) {
        if (wideBtn(a).contains(tx, ty)) {
            rtt::rnodeStop();
            sub_ = Sub::None;
            return true;
        }
        return false;
    }

    // ---- typing ----

    void finishTyping(Keyboard::Result r) {
        typing_ = false;
        if (r != Keyboard::Result::Done || kb_.length() == 0) return;
        const double mhz = atof(kb_.text());
        if (mhz < 150.0 || mhz > 960.0) {
            note("Out of range: 150 to 960 MHz");
            return;
        }
        rtt::Params p = rtt::params();
        p.freqHz = static_cast<uint32_t>(mhz * 1e6 + 0.5);
        rtt::setParams(p);
    }

    void note(const char* text) {
        strlcpy(note_, text, sizeof(note_));
        noteAt_ = millis();
    }

    Keyboard kb_;
    Sub sub_ = Sub::None;
    bool typing_ = false;
    uint8_t detailHash_[16] = {};
    int scroll_ = 0;
    bool canUp_ = false;
    bool canDown_ = false;
    uint32_t seen_ = 0;
    uint32_t lastDrawMs_ = 0;
    char note_[72] = "";
    uint32_t noteAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraReticulumScreen;
MANTIS_SCREEN(LoraReticulumScreen)

#endif  // MANTIS_HAS_DISPLAY
