// Mantis - screen "MeshCore": the MeshCore nodes heard, the readable channels' chat and the traffic,
// passively (the meshcore tool; the SX1262 is on the C5, driven over the link). Nodes lists every node whose
// advert was heard, most recent first - name, type, signal, hops, how long ago and, with both positions, the
// distance; a tap opens the node (key, path, position, its clock). Chat shows the group messages of the
// public channel and of the channels added under Keys (a "#hashtag" from its name, or a private one with
// its key). Traffic shows how many packets of each kind and the latest ones, with who sent them to whom.
// Preset cycles the EU 868 MeshCore radio presets. Receive only. Seventh of the LoRa tools (see
// docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "hal/hal.h"
#include "mantis_meshcore.h"
#include "tools/meshcore/meshcore.h"
#include "ui/draw.h"
#include "ui/keyboard.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

namespace mt = ::mantis::meshcoretool;
namespace mc = ::mantis::meshcore;

constexpr int16_t kLineH = 16;
constexpr int16_t kRowH = 36;

void ageText(uint32_t ms, char* out, size_t n) {
    const uint32_t s = (millis() - ms) / 1000;
    if (s < 60) snprintf(out, n, "%lus", static_cast<unsigned long>(s));
    else if (s < 3600) snprintf(out, n, "%lum", static_cast<unsigned long>(s / 60));
    else snprintf(out, n, "%luh", static_cast<unsigned long>(s / 3600));
}

void distText(int32_t m, char* out, size_t n) {
    if (m < 1000) snprintf(out, n, "%ld m", static_cast<long>(m));
    else if (m < 10000) snprintf(out, n, "%.2f km", m / 1000.0);
    else snprintf(out, n, "%.1f km", m / 1000.0);
}

// Word-wrap `text` to `maxW` pixels with the current font: the start and length of each line.
int wrapLines(Gfx& g, const char* text, int16_t maxW, const char* starts[], int lens[], int maxLines) {
    int n = 0;
    const char* p = text;
    char buf[170];
    while (*p != '\0' && n < maxLines) {
        while (*p == ' ') ++p;
        if (*p == '\0') break;
        int len = 0, lastSpace = -1;
        for (;;) {
            if (p[len] == '\0') break;
            const int next = len + 1;
            if (next >= static_cast<int>(sizeof(buf))) break;
            memcpy(buf, p, next);
            buf[next] = '\0';
            if (g.textWidth(buf) > maxW) break;
            if (p[len] == ' ') lastSpace = len;
            len = next;
        }
        if (len == 0) len = 1;
        else if (p[len] != '\0' && p[len] != ' ' && lastSpace > 0) len = lastSpace;
        starts[n] = p;
        lens[n] = len;
        ++n;
        p += len;
    }
    return n;
}

class LoraMeshCoreScreen : public Screen {
public:
    const char* title() const override { return "MeshCore"; }
    const char* subtitle() const override { return "Nodes, chat and traffic"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 157; }

    void enter() override {
        view_ = View::Nodes;
        detail_ = -1;
        channels_ = false;
        typing_ = false;
        scroll_ = 0;
        mt::start();
    }
    void leave() override { mt::stop(); }

    bool update() override {
        if (typing_) return false;  // the keyboard redraws on its own keys
        const uint32_t now = millis();
        if (mt::changes() != seen_ || now - lastDrawMs_ >= 2000 || (noteAt_ && now - noteAt_ > 3000)) {
            if (noteAt_ && now - noteAt_ > 3000) noteAt_ = 0;
            seen_ = mt::changes();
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
        if (detail_ >= 0) {
            drawDetail(g, a);
            return;
        }
        if (channels_) {
            drawChannels(g, a);
            return;
        }
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 24);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        char buf[64];
        const mc::Preset& pr = mc::preset(mt::presetIdx());

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        snprintf(buf, sizeof(buf), "%.3f SF%u", pr.freqHz / 1000000.0, pr.sf);
        g.drawString(buf, rx, static_cast<int16_t>(a.y + 6));
        const int16_t fw = static_cast<int16_t>(g.textWidth(buf) + 8);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, pr.name, x, static_cast<int16_t>(a.y + 4), static_cast<int16_t>(bw - fw));
        g.setFont(theme::kFontSmall);
        if (!mt::radioUp()) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Starting the radio...", sizeof(buf));
        } else {
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "%d nodes, %lu packets (%lu read)", mt::nodeCount(),
                     static_cast<unsigned long>(mt::packets()), static_cast<unsigned long>(mt::decoded()));
        }
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 26), bw);
        g.drawFastHLine(x, static_cast<int16_t>(a.y + 44), bw, theme::kSeparator);

        if (view_ == View::Nodes) drawNodes(g, a);
        else if (view_ == View::Chat) drawChat(g, a);
        else drawTraffic(g, a);

        const Btns b = btns(a);
        draw::arrowButton(g, b.up, true, canUp_);
        draw::arrowButton(g, b.down, false, canDown_);
        if (view_ == View::Nodes) snprintf(buf, sizeof(buf), "Chat %d", mt::chatCount());
        else if (view_ == View::Chat) strlcpy(buf, "Traffic", sizeof(buf));
        else strlcpy(buf, "Nodes", sizeof(buf));
        draw::button(g, b.view, buf, true);
        draw::button(g, b.action, view_ == View::Chat ? "Keys" : "Preset", true);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (typing_) {
            const Keyboard::Result r = kb_.tap(tx, ty, a);
            if (r == Keyboard::Result::None) return false;
            if (r != Keyboard::Result::Changed) finishTyping(r);
            return true;
        }
        if (detail_ >= 0) {  // any tap leaves the detail view
            detail_ = -1;
            return true;
        }
        if (channels_) return tapChannels(tx, ty, a);
        const Btns b = btns(a);
        // Nodes and Traffic: scroll_ = rows hidden above. Chat: scroll_ = messages hidden below.
        if (b.up.contains(tx, ty)) {
            if (canUp_) scroll_ += view_ == View::Chat ? 1 : -1;
            return true;
        }
        if (b.down.contains(tx, ty)) {
            if (canDown_) scroll_ += view_ == View::Chat ? -1 : 1;
            return true;
        }
        if (b.view.contains(tx, ty)) {
            view_ = view_ == View::Nodes ? View::Chat : view_ == View::Chat ? View::Traffic : View::Nodes;
            scroll_ = 0;
            return true;
        }
        if (b.action.contains(tx, ty)) {
            if (view_ == View::Chat) {
                channels_ = true;
                selected_ = -1;
            } else {
                mt::setPreset((mt::presetIdx() + 1) % mc::presetCount());
            }
            return true;
        }
        if (view_ == View::Nodes) {
            const Rect list = listArea(a);
            for (int r = 0; r < rows(a); ++r) {
                const int i = scroll_ + r;
                if (i >= mt::nodeCount()) break;
                const Rect rr = {list.x, static_cast<int16_t>(list.y + r * kRowH), list.w, kRowH};
                if (rr.contains(tx, ty)) {
                    memcpy(detailKey_, mt::node(i).pubKey, sizeof(detailKey_));
                    detail_ = i;
                    return true;
                }
            }
        }
        return false;
    }

    bool buttons(uint8_t fired) override {
        if (typing_) {  // the keyboard drives itself with the joystick
            if (fired & hal::BtnUp) kb_.moveSelection(-1);
            if (fired & hal::BtnDown) kb_.moveSelection(+1);
            if (fired & hal::BtnOk) {
                const Keyboard::Result r = kb_.activate();
                if (r == Keyboard::Result::Done || r == Keyboard::Result::Cancel) finishTyping(r);
            }
            if (fired & hal::BtnBack) finishTyping(Keyboard::Result::Cancel);
            return true;
        }
        if (detail_ >= 0 && (fired & (hal::BtnBack | hal::BtnOk))) {
            detail_ = -1;
            return true;
        }
        return false;
    }
    bool back() override {
        if (typing_) {
            finishTyping(Keyboard::Result::Cancel);
            return true;
        }
        if (detail_ >= 0) {
            detail_ = -1;
            return true;
        }
        if (channels_) {
            channels_ = false;
            return true;
        }
        return false;
    }
    bool subView() const override { return detail_ >= 0 || channels_ || typing_; }

private:
    enum class View : uint8_t { Nodes, Chat, Traffic };

    struct Btns { Rect up, down, view, action; };
    static Btns btns(const Rect& a) {
        const int16_t m = 8, gap = 6, bh = 40, arrow = 40;
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        const int16_t wide = static_cast<int16_t>((a.w - 2 * m - 2 * arrow - 3 * gap) / 2);
        Btns b;
        b.up = {static_cast<int16_t>(a.x + m), y, arrow, bh};
        b.down = {static_cast<int16_t>(a.x + m + arrow + gap), y, arrow, bh};
        b.view = {static_cast<int16_t>(a.x + m + 2 * (arrow + gap)), y, wide, bh};
        b.action = {static_cast<int16_t>(a.x + m + 2 * (arrow + gap) + wide + gap), y, wide, bh};
        return b;
    }
    static Rect listArea(const Rect& a) {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 48), static_cast<int16_t>(a.w - 16),
                static_cast<int16_t>(a.h - 48 - 52)};
    }
    static int rows(const Rect& a) { return listArea(a).h / kRowH; }

    void hint(Gfx& g, const Rect& list, const char* text) {
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, text, static_cast<int16_t>(list.x + 4), list.y, static_cast<int16_t>(list.w - 8), kLineH);
        canUp_ = canDown_ = false;
    }

    void drawNodes(Gfx& g, const Rect& a) {
        const Rect list = listArea(a);
        const int16_t x = static_cast<int16_t>(list.x + 4);
        const int16_t rx = static_cast<int16_t>(list.x + list.w - 4);
        const int16_t w = static_cast<int16_t>(list.w - 8);
        const int n = mt::nodeCount();
        if (scroll_ > (n > 0 ? n - 1 : 0)) scroll_ = n > 0 ? n - 1 : 0;
        if (scroll_ < 0) scroll_ = 0;
        if (n == 0) {
            hint(g, list,
                 "Listening for MeshCore adverts. Each node that announces itself appears here with its name, "
                 "type and position; repeaters advertise every few hours.");
            return;
        }
        char buf[64], age[8], dist[16];
        const int vis = rows(a);
        for (int r = 0; r < vis; ++r) {
            const int i = scroll_ + r;
            if (i >= n) break;
            const mt::Node& nd = mt::node(i);
            const int16_t y = static_cast<int16_t>(list.y + r * kRowH);
            draw::addControl({list.x, y, list.w, kRowH});
            g.setFont(theme::kFontSmall);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.setTextColor(theme::kText);
            snprintf(buf, sizeof(buf), "%d dBm", nd.rssi);
            g.drawString(buf, rx, static_cast<int16_t>(y + 2));
            const int16_t sw = static_cast<int16_t>(g.textWidth(buf) + 8);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(nd.name[0] ? theme::kAccent : theme::kText);
            mt::nodeLabel(nd, buf, sizeof(buf));
            draw::fitted(g, buf, x, static_cast<int16_t>(y + 2), static_cast<int16_t>(w - sw));
            ageText(nd.lastMs, age, sizeof(age));
            const int32_t d = mt::distanceM(nd);
            if (d >= 0) distText(d, dist, sizeof(dist));
            else dist[0] = '\0';
            const char* type = mc::nodeTypeName(nd.type);
            snprintf(buf, sizeof(buf), "%s%s%u hop%s  %s ago  %s", type, type[0] ? "  " : "", nd.hops,
                     nd.hops == 1 ? "" : "s", age, dist);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, buf, x, static_cast<int16_t>(y + 18), w);
            g.drawFastHLine(list.x, static_cast<int16_t>(y + kRowH - 1), list.w, theme::kSeparator);
        }
        canUp_ = scroll_ > 0;
        canDown_ = scroll_ + vis < n;
    }

    void drawChat(Gfx& g, const Rect& a) {
        const Rect list = listArea(a);
        const int16_t x = static_cast<int16_t>(list.x + 4);
        const int16_t w = static_cast<int16_t>(list.w - 8);
        const int16_t rx = static_cast<int16_t>(list.x + list.w - 4);
        const int n = mt::chatCount();
        g.setFont(theme::kFontSmall);
        if (n == 0) {
            char text[96];
            snprintf(text, sizeof(text), "No group messages heard yet on the %d channel%s known (Keys).",
                     mt::channelCount(), mt::channelCount() == 1 ? "" : "s");
            hint(g, list, text);
            return;
        }
        if (scroll_ > n - 1) scroll_ = n - 1;
        if (scroll_ < 0) scroll_ = 0;
        int16_t bottom = static_cast<int16_t>(list.y + list.h);
        bool more = false;
        for (int i = n - 1 - scroll_; i >= 0; --i) {
            const mt::ChatLine& c = mt::chat(i);
            const char* starts[8];
            int lens[8];
            const int lines = wrapLines(g, c.text, w, starts, lens, 8);
            const int16_t h = static_cast<int16_t>(kLineH * (1 + lines) + 4);
            if (bottom - h < list.y) {
                more = true;
                break;
            }
            bottom = static_cast<int16_t>(bottom - h);
            char head[72], sig[16];
            const char* ch = c.channel < mt::channelCount() ? mt::channel(c.channel).name : "?";
            if (c.channel == 0) snprintf(head, sizeof(head), "%s  %s", c.sender, c.time);
            else snprintf(head, sizeof(head), "%s  %s  %s", ch, c.sender, c.time);
            snprintf(sig, sizeof(sig), "%d dBm", c.rssi);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.setTextColor(theme::kTextDim);
            g.drawString(sig, rx, bottom);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::fitted(g, head, x, bottom, static_cast<int16_t>(w - g.textWidth(sig) - 8));
            g.setTextColor(theme::kText);
            char line[170];
            for (int k = 0; k < lines; ++k) {
                const int cap = static_cast<int>(sizeof(line)) - 1;
                const int m = lens[k] < cap ? lens[k] : cap;
                memcpy(line, starts[k], m);
                line[m] = '\0';
                g.drawString(line, x, static_cast<int16_t>(bottom + kLineH * (1 + k)));
            }
        }
        canUp_ = more;           // older messages above
        canDown_ = scroll_ > 0;  // newer ones below
    }

    void drawTraffic(Gfx& g, const Rect& a) {
        const Rect list = listArea(a);
        const int16_t x = static_cast<int16_t>(list.x + 4);
        const int16_t w = static_cast<int16_t>(list.w - 8);
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        // The counts, then the latest packets (newest first).
        char counts[160] = "";
        for (uint8_t t = 0; t < 16; ++t) {
            if (mt::typeCount(t) == 0) continue;
            char one[32];
            snprintf(one, sizeof(one), "%s%s %lu", counts[0] ? ", " : "", mc::payloadTypeName(t),
                     static_cast<unsigned long>(mt::typeCount(t)));
            strlcat(counts, one, sizeof(counts));
        }
        if (mt::notMeshCore()) {
            char one[40];
            snprintf(one, sizeof(one), "%snot MeshCore %lu", counts[0] ? ", " : "",
                     static_cast<unsigned long>(mt::notMeshCore()));
            strlcat(counts, one, sizeof(counts));
        }
        if (counts[0] == '\0') {
            hint(g, list, "No MeshCore packets heard yet. Each one is counted here by kind (advert, group "
                          "text, direct text, ack, path...) and the latest are listed.");
            return;
        }
        g.setTextColor(theme::kText);
        int16_t y = draw::wrapped(g, counts, x, list.y, w, kLineH);
        y = static_cast<int16_t>(y + 4);
        // Each packet on two lines: how long ago, kind, route and signal; then what it says.
        constexpr int16_t kEntryH = 2 * kLineH + 2;
        const int n = mt::logCount();
        const int vis = (list.y + list.h - y) / kEntryH;
        if (scroll_ > (n > vis ? n - vis : 0)) scroll_ = n > vis ? n - vis : 0;
        if (scroll_ < 0) scroll_ = 0;
        char line[96], age[8], hops[12];
        for (int r = 0; r < vis; ++r) {
            const int i = n - 1 - scroll_ - r;
            if (i < 0) break;
            const mt::LogLine& l = mt::logLine(i);
            const int16_t ey = static_cast<int16_t>(y + r * kEntryH);
            ageText(l.ms, age, sizeof(age));
            if (l.hops) snprintf(hops, sizeof(hops), " %u hop%s", l.hops, l.hops == 1 ? "" : "s");
            else hops[0] = '\0';
            snprintf(line, sizeof(line), "%s  %s, %s%s  %d dBm", age, mc::payloadTypeName(l.type),
                     mc::routeTypeName(l.route), hops, l.rssi);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, line, x, ey, w);
            g.setTextColor(l.type == mc::Advert || l.type == mc::GrpTxt ? theme::kAccent : theme::kText);
            draw::fitted(g, l.text, static_cast<int16_t>(x + 8), static_cast<int16_t>(ey + kLineH),
                         static_cast<int16_t>(w - 8));
        }
        canUp_ = scroll_ > 0;
        canDown_ = scroll_ + vis < n;
    }

    void drawDetail(Gfx& g, const Rect& a) {
        bool amb = false;
        const mt::Node* nd = mt::findNode(detailKey_, sizeof(detailKey_), &amb);
        if (nd == nullptr) {
            detail_ = -1;
            return;
        }
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        int16_t y = static_cast<int16_t>(a.y + 6);
        char buf[64];
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        mt::nodeLabel(*nd, buf, sizeof(buf));
        draw::fitted(g, buf, x, y, static_cast<int16_t>(a.w - 24));
        y = static_cast<int16_t>(y + 24);
        g.setFont(theme::kFontSmall);
        auto row = [&](const char* label, const char* value) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(label, x, y);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            const int16_t lw = static_cast<int16_t>(g.textWidth(label) + 10);
            if (g.textWidth(value) > rx - x - lw) {  // too long: cut it from the left edge of the value column
                g.setTextDatum(lgfx::textdatum_t::top_left);
                draw::fitted(g, value, static_cast<int16_t>(x + lw), y, static_cast<int16_t>(rx - x - lw));
            } else {
                g.drawString(value, rx, y);
            }
            y = static_cast<int16_t>(y + 18);
        };
        const char* type = mc::nodeTypeName(nd->type);
        row("Type", type[0] ? type : "-");
        for (int k = 0; k < 6; ++k) snprintf(buf + 2 * k, 3, "%02x", nd->pubKey[k]);
        strlcat(buf, "...", sizeof(buf));
        row("Key", buf);
        snprintf(buf, sizeof(buf), "%d dBm, SNR %d", nd->rssi, nd->snr);
        row("Signal", buf);
        char age[8];
        ageText(nd->lastMs, age, sizeof(age));
        if (nd->flood) snprintf(buf, sizeof(buf), "%s ago, %u hop%s", age, nd->hops, nd->hops == 1 ? "" : "s");
        else snprintf(buf, sizeof(buf), "%s ago, zero hop", age);
        row("Heard", buf);
        if (nd->pathN) {
            buf[0] = '\0';
            for (int k = 0; k < nd->pathN; ++k) {
                bool pAmb = false;
                const mt::Node* r = mt::findNode(nd->path + k * nd->hashSize, nd->hashSize, &pAmb);
                char one[24];
                if (r && !pAmb && r->name[0]) snprintf(one, sizeof(one), "%s", r->name);
                else {
                    one[0] = '\0';
                    for (int b = 0; b < nd->hashSize; ++b)
                        snprintf(one + 2 * b, sizeof(one) - 2 * b, "%02x", nd->path[k * nd->hashSize + b]);
                }
                if (k) strlcat(buf, ", ", sizeof(buf));
                strlcat(buf, one, sizeof(buf));
            }
            row("Via", buf);
        }
        if (nd->hasLocation) {
            snprintf(buf, sizeof(buf), "%.5f, %.5f", nd->latE6 / 1e6, nd->lonE6 / 1e6);
            row("Position", buf);
            const int32_t d = mt::distanceM(*nd);
            if (d >= 0) {
                char dist[16];
                distText(d, dist, sizeof(dist));
                row("Distance", dist);
            } else {
                row("Distance", "no GPS fix here");
            }
        }
        if (nd->advertTime > 1600000000u) {
            const time_t t = static_cast<time_t>(nd->advertTime);
            struct tm tmv;
            gmtime_r(&t, &tmv);
            snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d UTC", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                     tmv.tm_hour, tmv.tm_min);
        } else {
            strlcpy(buf, "not set", sizeof(buf));
        }
        row("Its clock", buf);
        snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(nd->adverts));
        row("Adverts", buf);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Tap to go back", x, static_cast<int16_t>(a.y + a.h - 20));
    }

    // Channels: the public one and the added ones, with their message counts; Add opens the keyboard,
    // Remove deletes the selected added channel.
    struct ChBtns { Rect add, remove; };
    static ChBtns chBtns(const Rect& a) {
        const int16_t m = 8, gap = 6, bh = 40;
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        const int16_t wide = static_cast<int16_t>((a.w - 2 * m - gap) / 2);
        return {{static_cast<int16_t>(a.x + m), y, wide, bh},
                {static_cast<int16_t>(a.x + m + wide + gap), y, wide, bh}};
    }

    void drawChannels(Gfx& g, const Rect& a) {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        const int16_t w = static_cast<int16_t>(a.w - 24);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Channels", x, static_cast<int16_t>(a.y + 4));
        g.setFont(theme::kFontSmall);
        char buf[64];
        for (int i = 0; i < mt::channelCount(); ++i) {
            const mt::Channel& c = mt::channel(i);
            const int16_t y = static_cast<int16_t>(a.y + 32 + i * kRowH);
            const Rect rr = {static_cast<int16_t>(a.x + 8), y, static_cast<int16_t>(a.w - 16), kRowH};
            if (i > 0) draw::addControl(rr);
            if (i == selected_) g.drawRect(rr.x, rr.y, rr.w, rr.h - 2, theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kText);
            draw::fitted(g, c.name, x, static_cast<int16_t>(y + 2), static_cast<int16_t>(w - 70));
            g.setTextDatum(lgfx::textdatum_t::top_right);
            snprintf(buf, sizeof(buf), "%lu msg", static_cast<unsigned long>(c.messages));
            g.drawString(buf, rx, static_cast<int16_t>(y + 2));
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kTextDim);
            if (i == 0) snprintf(buf, sizeof(buf), "published key, hash 0x%02X", c.hash);
            else if (c.name[0] == '#') snprintf(buf, sizeof(buf), "key from the name, hash 0x%02X", c.hash);
            else snprintf(buf, sizeof(buf), "%u-byte key, hash 0x%02X", c.keyLen, c.hash);
            g.drawString(buf, x, static_cast<int16_t>(y + 18));
        }
        const int16_t infoY = static_cast<int16_t>(a.y + 32 + mt::channelCount() * kRowH + 6);
        g.setTextColor(noteAt_ ? theme::kWarning : theme::kTextDim);
        draw::wrapped(g,
                      noteAt_ ? note_
                              : "Add: #name for a hashtag channel, or a name and its key (hex or base64). Tap an "
                                "added channel to select it for Remove.",
                      x, infoY, w, kLineH);
        const ChBtns b = chBtns(a);
        draw::button(g, b.add, "Add", mt::channelCount() < mt::kMaxChannels);
        draw::button(g, b.remove, "Remove", selected_ > 0);
    }

    bool tapChannels(int16_t tx, int16_t ty, const Rect& a) {
        const ChBtns b = chBtns(a);
        if (b.add.contains(tx, ty)) {
            if (mt::channelCount() < mt::kMaxChannels) {
                kb_.open("#name, or name and key", "", 70);
                typing_ = true;
            }
            return true;
        }
        if (b.remove.contains(tx, ty)) {
            if (selected_ > 0 && mt::removeChannel(selected_)) note("Removed");
            selected_ = -1;
            return true;
        }
        for (int i = 1; i < mt::channelCount(); ++i) {
            const Rect rr = {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 32 + i * kRowH),
                             static_cast<int16_t>(a.w - 16), kRowH};
            if (rr.contains(tx, ty)) {
                selected_ = selected_ == i ? -1 : i;
                return true;
            }
        }
        return false;
    }

    void finishTyping(Keyboard::Result r) {
        typing_ = false;
        if (r != Keyboard::Result::Done || kb_.length() == 0) return;
        note(mt::addChannel(kb_.text()) ? "Added" : "Not added: use #name, or a name and a 16 or 32-byte key");
    }

    void note(const char* text) {
        strlcpy(note_, text, sizeof(note_));
        noteAt_ = millis();
    }

    Keyboard kb_;
    View view_ = View::Nodes;
    int detail_ = -1;            // the node shown in detail (detailKey_), -1 = the list
    uint8_t detailKey_[32] = {};
    bool channels_ = false;
    bool typing_ = false;
    int selected_ = -1;          // the added channel selected for Remove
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

using mantis::ui::LoraMeshCoreScreen;
MANTIS_SCREEN(LoraMeshCoreScreen)

#endif  // MANTIS_HAS_DISPLAY
