// Mantis - screen "MeshCore": a MeshCore chat node on the device (the meshcore tool; the SX1262 is on the
// C5, driven over the link). Nodes lists every node whose advert was heard, most recent first - name, type,
// signal, hops, how long ago and, with both positions, the distance; a tap opens the node (key, path,
// position, its clock) with Message. Chats lists the conversations - the channels and the direct messages -
// with what is new; a conversation shows the messages as cards (the shared chat look, ui/chat.h) and a
// compose bar that opens the keyboard. Setup sets this node's name, the preset, the position in its advert,
// the transmit power, the channels (a "#hashtag" from its name, or a private one with its key), shows the
// traffic, and sends our advert - to the neighbours or through the mesh. Eighth of the LoRa tools in the
// menu (see docs/tools/lora.md).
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
#include "ui/chat.h"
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
constexpr int16_t kConvH = 42;
constexpr int16_t kSetH = 30;
constexpr int kMaxConv = 16;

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

struct Conv {
    uint32_t peer = 0;
    uint8_t chan = 0;
    int last = -1;
    int unread = 0;
};

bool lineIn(const mt::ChatLine& c, uint32_t peer, uint8_t chan) {
    return peer ? c.peer == peer : (c.peer == 0 && c.channel == chan);
}

class LoraMeshCoreScreen : public Screen {
public:
    const char* title() const override { return "MeshCore"; }
    const char* subtitle() const override { return "Nodes, chat and traffic"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 154; }

    void enter() override {
        sub_ = Sub::None;
        typing_ = Typing::None;
        scroll_ = 0;
        mt::start();
    }
    void leave() override { mt::stop(); }

    bool update() override {
        if (typing_ != Typing::None) return false;
        const uint32_t now = millis();
        const bool noteOver = noteAt_ && now - noteAt_ > 3000;
        if (mt::changes() != seen_ || now - lastDrawMs_ >= 2000 || noteOver) {
            if (noteOver) noteAt_ = 0;
            seen_ = mt::changes();
            lastDrawMs_ = now;
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        if (typing_ != Typing::None) {
            kb_.draw(g, a);
            return;
        }
        switch (sub_) {
        case Sub::Detail: drawDetail(g, a); return;
        case Sub::Chats: drawChats(g, a); return;
        case Sub::Thread: drawThread(g, a); return;
        case Sub::Setup: drawSetup(g, a); return;
        case Sub::Channels: drawChannels(g, a); return;
        case Sub::Traffic: drawTraffic(g, a); return;
        default: break;
        }
        drawMain(g, a);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (typing_ != Typing::None) {
            const Keyboard::Result r = kb_.tap(tx, ty, a);
            if (r == Keyboard::Result::None) return false;
            if (r != Keyboard::Result::Changed) finishTyping(r);
            return true;
        }
        switch (sub_) {
        case Sub::Detail: return tapDetail(tx, ty, a);
        case Sub::Chats: return tapChats(tx, ty, a);
        case Sub::Thread: return tapThread(tx, ty, a);
        case Sub::Setup: return tapSetup(tx, ty, a);
        case Sub::Channels: return tapChannels(tx, ty, a);
        case Sub::Traffic: return tapTraffic(tx, ty, a);
        default: return tapMain(tx, ty, a);
        }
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
        return false;
    }

    bool back() override {
        if (typing_ != Typing::None) {
            finishTyping(Keyboard::Result::Cancel);
            return true;
        }
        switch (sub_) {
        case Sub::None: return false;
        case Sub::Thread: sub_ = fromNode_ ? Sub::Detail : Sub::Chats; break;
        case Sub::Channels:
        case Sub::Traffic: sub_ = Sub::Setup; break;
        default: sub_ = Sub::None; break;
        }
        scroll_ = 0;
        return true;
    }
    bool subView() const override { return sub_ != Sub::None || typing_ != Typing::None; }

private:
    enum class Sub : uint8_t { None, Detail, Chats, Thread, Setup, Channels, Traffic };
    enum class Typing : uint8_t { None, Message, Name, Channel };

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
    struct Pair { Rect a, b; };
    static Pair pair(const Rect& a) {
        const int16_t m = 8, gap = 6, bh = 40;
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        const int16_t wide = static_cast<int16_t>((a.w - 2 * m - gap) / 2);
        return {{static_cast<int16_t>(a.x + m), y, wide, bh}, {static_cast<int16_t>(a.x + m + wide + gap), y, wide, bh}};
    }
    static Rect wideBtn(const Rect& a) {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + a.h - 46), static_cast<int16_t>(a.w - 16), 40};
    }
    static Rect listArea(const Rect& a) {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 48), static_cast<int16_t>(a.w - 16),
                static_cast<int16_t>(a.h - 48 - 52)};
    }

    // ---- conversations ----

    int buildConvs(Conv* out) {
        int n = 0;
        for (int i = 0; i < mt::channelCount() && n < kMaxConv; ++i) {
            out[n] = Conv{};
            out[n].chan = static_cast<uint8_t>(i);
            ++n;
        }
        for (int i = 0; i < mt::chatCount(); ++i) {
            const mt::ChatLine& c = mt::chat(i);
            int k = -1;
            for (int j = 0; j < n; ++j)
                if (lineIn(c, out[j].peer, out[j].chan)) {
                    k = j;
                    break;
                }
            if (k < 0) {
                if (c.peer == 0 || n >= kMaxConv) continue;
                out[n] = Conv{};
                out[n].peer = c.peer;
                k = n++;
            }
            out[k].last = i;
            if (!c.mine && c.seq > readSeq(out[k].peer, out[k].chan)) ++out[k].unread;
        }
        if (openPeer_ && n < kMaxConv) {
            bool have = false;
            for (int j = 0; j < n; ++j) have = have || out[j].peer == openPeer_;
            if (!have) {
                out[n] = Conv{};
                out[n].peer = openPeer_;
                ++n;
            }
        }
        return n;
    }

    uint32_t readSeq(uint32_t peer, uint8_t chan) const {
        const uint32_t key = peer ? peer : (0xFF000000u | chan);
        for (int i = 0; i < kMaxConv; ++i)
            if (readKey_[i] == key) return readSeq_[i];
        return 0;
    }
    void markRead(uint32_t peer, uint8_t chan) {
        uint32_t seq = 0;
        for (int i = 0; i < mt::chatCount(); ++i)
            if (lineIn(mt::chat(i), peer, chan) && mt::chat(i).seq > seq) seq = mt::chat(i).seq;
        const uint32_t key = peer ? peer : (0xFF000000u | chan);
        int slot = -1;
        for (int i = 0; i < kMaxConv; ++i)
            if (readKey_[i] == key) slot = i;
        if (slot < 0) {
            slot = readNext_;
            readNext_ = (readNext_ + 1) % kMaxConv;
            readKey_[slot] = key;
        }
        readSeq_[slot] = seq;
    }
    int totalUnread() {
        Conv convs[kMaxConv];
        const int n = buildConvs(convs);
        int u = 0;
        for (int i = 0; i < n; ++i) u += convs[i].unread;
        return u;
    }
    void convTitle(uint32_t peer, uint8_t chan, char* out, size_t n) {
        if (peer) mt::peerLabel(peer, out, static_cast<unsigned>(n));
        else snprintf(out, n, "%s", chan < mt::channelCount() ? mt::channel(chan).name : "?");
    }

    // ---- main: the nodes ----

    void drawMain(Gfx& g, const Rect& a) {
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
        drawNodes(g, a);
        const Btns b = btns(a);
        draw::arrowButton(g, b.up, true, canUp_);
        draw::arrowButton(g, b.down, false, canDown_);
        const int u = totalUnread();
        if (u > 0) snprintf(buf, sizeof(buf), "Chats %d", u);
        else strlcpy(buf, "Chats", sizeof(buf));
        draw::button(g, b.a, buf, true);
        draw::button(g, b.b, "Setup", true);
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
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "Listening for MeshCore adverts. This node greets its neighbours; the others appear "
                             "here with their name, type and position as their adverts are heard.",
                          x, list.y, w, kLineH);
            canUp_ = canDown_ = false;
            return;
        }
        char buf[64], age[8], dist[16];
        const int vis = list.h / kRowH;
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
            sub_ = Sub::Chats;
            scroll_ = 0;
            return true;
        }
        if (b.b.contains(tx, ty)) {
            sub_ = Sub::Setup;
            return true;
        }
        const Rect list = listArea(a);
        for (int r = 0; r < list.h / kRowH; ++r) {
            const int i = scroll_ + r;
            if (i >= mt::nodeCount()) break;
            const Rect rr = {list.x, static_cast<int16_t>(list.y + r * kRowH), list.w, kRowH};
            if (rr.contains(tx, ty)) {
                memcpy(detailKey_, mt::node(i).pubKey, sizeof(detailKey_));
                sub_ = Sub::Detail;
                return true;
            }
        }
        return false;
    }

    // ---- a node ----

    void drawDetail(Gfx& g, const Rect& a) {
        const mt::Node* nd = mt::findNode(detailKey_, sizeof(detailKey_));
        if (nd == nullptr) {
            sub_ = Sub::None;
            return;
        }
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        int16_t y = static_cast<int16_t>(a.y + 6);
        char buf[64];
        mt::nodeLabel(*nd, buf, sizeof(buf));
        chat::avatar(g, static_cast<int16_t>(x + 12), static_cast<int16_t>(y + 10), 12, buf, chat::colorFor(buf));
        g.setFont(theme::kFontBold);
        g.setTextColor(chat::colorFor(buf));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, buf, static_cast<int16_t>(x + 32), static_cast<int16_t>(y + 2), static_cast<int16_t>(a.w - 56));
        y = static_cast<int16_t>(y + 28);
        g.setFont(theme::kFontSmall);
        auto row = [&](const char* label, const char* value) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(label, x, y);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            const int16_t lw = static_cast<int16_t>(g.textWidth(label) + 10);
            if (g.textWidth(value) > rx - x - lw) {
                g.setTextDatum(lgfx::textdatum_t::top_left);
                draw::fitted(g, value, static_cast<int16_t>(x + lw), y, static_cast<int16_t>(rx - x - lw));
            } else {
                g.drawString(value, rx, y);
            }
            y = static_cast<int16_t>(y + 17);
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
        draw::button(g, wideBtn(a), "Message", mt::canTalk() && mt::myKey() != nullptr);
    }

    bool tapDetail(int16_t tx, int16_t ty, const Rect& a) {
        if (wideBtn(a).contains(tx, ty)) {
            const mt::Node* nd = mt::findNode(detailKey_, sizeof(detailKey_));
            if (nd) openThread(mt::peerOf(*nd), 0, true);
            return true;
        }
        return false;
    }

    // ---- the conversations ----

    Rect chatList(const Rect& a) const {
        return {static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + 40), static_cast<int16_t>(a.w - 12),
                static_cast<int16_t>(a.h - 40 - 52)};
    }

    void drawChats(Gfx& g, const Rect& a) {
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 24),
                         "Chats", "Channels and direct messages", theme::kAccent);
        Conv convs[kMaxConv];
        const int n = buildConvs(convs);
        const Rect list = chatList(a);
        const int vis = list.h / kConvH;
        if (scroll_ > (n > vis ? n - vis : 0)) scroll_ = n > vis ? n - vis : 0;
        if (scroll_ < 0) scroll_ = 0;
        char title[48], preview[200];
        for (int r = 0; r < vis; ++r) {
            const int i = scroll_ + r;
            if (i >= n) break;
            const Conv& c = convs[i];
            convTitle(c.peer, c.chan, title, sizeof(title));
            const char* when = "";
            if (c.last >= 0) {
                const mt::ChatLine& l = mt::chat(c.last);
                snprintf(preview, sizeof(preview), "%s: %s", l.mine ? "You" : l.sender, l.text);
                when = l.time;
            } else {
                strlcpy(preview, c.peer ? "No messages yet" : (c.chan == 0 ? "Public channel" : "Your channel"),
                        sizeof(preview));
            }
            const Rect rr = {list.x, static_cast<int16_t>(list.y + r * kConvH), list.w, kConvH};
            chat::drawConversationRow(g, rr, title, preview, when, c.unread, chat::colorFor(title), c.peer == 0);
        }
        canUp_ = scroll_ > 0;
        canDown_ = scroll_ + vis < n;
        const Btns b = btns(a);
        draw::arrowButton(g, b.up, true, canUp_);
        draw::arrowButton(g, b.down, false, canDown_);
    }

    bool tapChats(int16_t tx, int16_t ty, const Rect& a) {
        const Btns b = btns(a);
        if (b.up.contains(tx, ty)) {
            if (canUp_) --scroll_;
            return true;
        }
        if (b.down.contains(tx, ty)) {
            if (canDown_) ++scroll_;
            return true;
        }
        Conv convs[kMaxConv];
        const int n = buildConvs(convs);
        const Rect list = chatList(a);
        for (int r = 0; r < list.h / kConvH; ++r) {
            const int i = scroll_ + r;
            if (i >= n) break;
            const Rect rr = {list.x, static_cast<int16_t>(list.y + r * kConvH), list.w, kConvH};
            if (rr.contains(tx, ty)) {
                openThread(convs[i].peer, convs[i].chan, false);
                return true;
            }
        }
        return false;
    }

    void openThread(uint32_t peer, uint8_t chan, bool fromNode) {
        openPeer_ = peer;
        openChan_ = chan;
        fromNode_ = fromNode;
        sub_ = Sub::Thread;
        scroll_ = 0;
        markRead(peer, chan);
    }

    struct ThreadCtx {
        int idx[mt::kMaxChat];
        char status[4][40];
        int slot = 0;
    };

    static void cardFor(int i, chat::Card& c, void* vctx) {
        ThreadCtx& t = *static_cast<ThreadCtx*>(vctx);
        const mt::ChatLine& l = mt::chat(t.idx[i]);
        char* status = t.status[t.slot];
        t.slot = (t.slot + 1) % 4;
        c.name = l.sender;
        c.text = l.text;
        c.time = l.time;
        c.mine = l.mine;
        c.rssi = l.rssi;
        c.snr = l.snr;
        c.showSignal = !l.mine && l.rssi != 0;
        if (l.mine) {
            const bool dm = l.peer != 0;
            switch (l.state) {
            case mt::Sent::Queued: strlcpy(status, "sending...", 40); break;
            case mt::Sent::OnAir: strlcpy(status, dm ? "sent, waiting for the ack" : "sent", 40); break;
            case mt::Sent::Relayed: snprintf(status, 40, "sent, repeated %u time%s", l.relays, l.relays == 1 ? "" : "s"); break;
            case mt::Sent::Delivered: strlcpy(status, "delivered", 40); break;
            case mt::Sent::Failed: strlcpy(status, "not delivered", 40); break;
            default: status[0] = '\0'; break;
            }
            c.status = status;
            c.statusColor = l.state == mt::Sent::Delivered || l.state == mt::Sent::Relayed ? theme::kAccent
                            : l.state == mt::Sent::Failed                                 ? theme::kError
                                                                                          : 0;
        }
    }

    Rect threadArea(const Rect& a) const {
        return {a.x, static_cast<int16_t>(a.y + 40), a.w, static_cast<int16_t>(a.h - 40 - 44)};
    }
    Rect composer(const Rect& a) const {
        return {static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + a.h - 40), static_cast<int16_t>(a.w - 12), 34};
    }
    Rect hdrUp(const Rect& a) const { return {static_cast<int16_t>(a.x + a.w - 76), static_cast<int16_t>(a.y + 4), 32, 30}; }
    Rect hdrDown(const Rect& a) const { return {static_cast<int16_t>(a.x + a.w - 40), static_cast<int16_t>(a.y + 4), 32, 30}; }

    void drawThread(Gfx& g, const Rect& a) {
        char title[48];
        convTitle(openPeer_, openChan_, title, sizeof(title));
        const char* subtitle = openPeer_ ? "Direct, encrypted" : (openChan_ == 0 ? "Public channel" : "Your channel");
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 96),
                         title, subtitle, chat::colorFor(title));
        ThreadCtx t;
        int n = 0;
        for (int i = 0; i < mt::chatCount() && n < mt::kMaxChat; ++i)
            if (lineIn(mt::chat(i), openPeer_, openChan_)) t.idx[n++] = i;
        if (scroll_ > (n > 0 ? n - 1 : 0)) scroll_ = n > 0 ? n - 1 : 0;
        if (scroll_ < 0) scroll_ = 0;
        const Rect area = threadArea(a);
        bool more = false;
        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, openPeer_ ? "No messages with this node yet. Write the first one below."
                                       : "No messages on this channel yet.",
                          static_cast<int16_t>(a.x + 12), static_cast<int16_t>(area.y + 8), static_cast<int16_t>(a.w - 24),
                          kLineH);
        } else {
            more = chat::drawThread(g, area, n, scroll_, &cardFor, &t);
        }
        canUp_ = more;
        canDown_ = scroll_ > 0;
        draw::arrowButton(g, hdrUp(a), true, canUp_);
        draw::arrowButton(g, hdrDown(a), false, canDown_);
        const bool can = mt::running() && mt::canTalk() && mt::myKey() != nullptr;
        chat::drawComposer(g, composer(a), noteAt_ ? note_ : "Type a message...", can);
        if (scroll_ == 0) markRead(openPeer_, openChan_);
    }

    bool tapThread(int16_t tx, int16_t ty, const Rect& a) {
        if (hdrUp(a).contains(tx, ty)) {
            if (canUp_) ++scroll_;
            return true;
        }
        if (hdrDown(a).contains(tx, ty)) {
            if (canDown_) --scroll_;
            return true;
        }
        if (composer(a).contains(tx, ty)) {
            if (!(mt::canTalk() && mt::myKey())) return true;
            typing_ = Typing::Message;
            kb_.open(openPeer_ ? "Direct message" : "Message to the channel", "", 128);
            return true;
        }
        return false;
    }

    // ---- setup ----

    static constexpr int kSetupRows = 6;
    void drawSetup(Gfx& g, const Rect& a) {
        char sub[64];
        if (noteAt_) {
            strlcpy(sub, note_, sizeof(sub));
        } else if (mt::myKey()) {
            const uint8_t* k = mt::myKey();
            snprintf(sub, sizeof(sub), "Key %02x%02x%02x%02x%02x%02x...; tap a line", k[0], k[1], k[2], k[3], k[4], k[5]);
        } else {
            strlcpy(sub, "No identity: this build cannot sign", sizeof(sub));
        }
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 24),
                         "Setup", sub, theme::kAccent);
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        char buf[48];
        for (int r = 0; r < kSetupRows; ++r) {
            const int16_t y = static_cast<int16_t>(a.y + 42 + r * kSetH);
            const Rect rr = {static_cast<int16_t>(a.x + 6), y, static_cast<int16_t>(a.w - 12), static_cast<int16_t>(kSetH - 3)};
            draw::addControl(rr);
            g.fillRoundRect(rr.x, rr.y, rr.w, rr.h, 6, theme::kPanel);
            const char* label = "";
            switch (r) {
            case 0: label = "Name"; strlcpy(buf, mt::myName(), sizeof(buf)); break;
            case 1: label = "Preset"; strlcpy(buf, mt::presetName(), sizeof(buf)); break;
            case 2:
                label = "Position";
                strlcpy(buf, mt::locationMode() == 0 ? "not shared" : mt::locationMode() == 1 ? "rounded (~1 km)" : "precise",
                        sizeof(buf));
                break;
            case 3: label = "Power"; snprintf(buf, sizeof(buf), "%d dBm", mt::txDbm()); break;
            case 4: label = "Channels"; snprintf(buf, sizeof(buf), "%d", mt::channelCount()); break;
            default: label = "Traffic"; snprintf(buf, sizeof(buf), "%lu packets", static_cast<unsigned long>(mt::packets())); break;
            }
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            g.drawString(label, static_cast<int16_t>(x + 2), static_cast<int16_t>(y + rr.h / 2));
            const int16_t lw = static_cast<int16_t>(g.textWidth(label) + 12);
            g.setTextColor(theme::kText);
            if (g.textWidth(buf) > rx - x - lw - 6) {
                g.setTextDatum(lgfx::textdatum_t::middle_left);
                draw::fitted(g, buf, static_cast<int16_t>(x + lw), static_cast<int16_t>(y + rr.h / 2),
                             static_cast<int16_t>(rx - x - lw - 6));
            } else {
                g.setTextDatum(lgfx::textdatum_t::middle_right);
                g.drawString(buf, static_cast<int16_t>(rx - 4), static_cast<int16_t>(y + rr.h / 2));
            }
        }
        const Pair p = pair(a);
        const bool can = mt::running() && mt::myKey() != nullptr;
        draw::button(g, p.a, "Advert", can);
        draw::button(g, p.b, "Flood it", can);
    }

    bool tapSetup(int16_t tx, int16_t ty, const Rect& a) {
        const Pair p = pair(a);
        if (p.a.contains(tx, ty)) {
            mt::advert(false);
            note("Advert sent to the neighbours");
            return true;
        }
        if (p.b.contains(tx, ty)) {
            mt::advert(true);
            note("Advert sent through the mesh");
            return true;
        }
        for (int r = 0; r < kSetupRows; ++r) {
            const Rect rr = {static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + 42 + r * kSetH),
                             static_cast<int16_t>(a.w - 12), static_cast<int16_t>(kSetH - 3)};
            if (!rr.contains(tx, ty)) continue;
            switch (r) {
            case 0:
                typing_ = Typing::Name;
                kb_.open("This node's name", mt::myName(), 31);
                break;
            case 1: mt::setPreset((mt::presetIdx() + 1) % mc::presetCount()); break;
            case 2: mt::setLocationMode(static_cast<uint8_t>((mt::locationMode() + 1) % 3)); break;
            case 3: {
                static const int steps[] = {10, 14, 17, 20, 22};
                int next = steps[0];
                for (int s : steps)
                    if (s > mt::txDbm()) {
                        next = s;
                        break;
                    }
                mt::setTxDbm(next);
                break;
            }
            case 4:
                sub_ = Sub::Channels;
                selected_ = -1;
                break;
            default:
                sub_ = Sub::Traffic;
                scroll_ = 0;
                break;
            }
            return true;
        }
        return false;
    }

    // ---- channels ----

    void drawChannels(Gfx& g, const Rect& a) {
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 24),
                         "Channels", "The keys of the readable channels", theme::kAccent);
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        char buf[64];
        for (int i = 0; i < mt::channelCount(); ++i) {
            const mt::Channel& c = mt::channel(i);
            const int16_t y = static_cast<int16_t>(a.y + 42 + i * kRowH);
            const Rect rr = {static_cast<int16_t>(a.x + 6), y, static_cast<int16_t>(a.w - 12), static_cast<int16_t>(kRowH - 3)};
            if (i > 0) draw::addControl(rr);
            g.fillRoundRect(rr.x, rr.y, rr.w, rr.h, 6, i == selected_ ? theme::kPanelSel : theme::kPanel);
            if (i == selected_) g.drawRoundRect(rr.x, rr.y, rr.w, rr.h, 6, theme::kAccent);
            g.setFont(theme::kFontSmall);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kText);
            draw::fitted(g, c.name, static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), static_cast<int16_t>(a.w - 100));
            g.setTextDatum(lgfx::textdatum_t::top_right);
            snprintf(buf, sizeof(buf), "%lu msg", static_cast<unsigned long>(c.messages));
            g.drawString(buf, static_cast<int16_t>(rx - 4), static_cast<int16_t>(y + 2));
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kTextDim);
            if (i == 0) snprintf(buf, sizeof(buf), "published key, hash 0x%02X", c.hash);
            else if (c.name[0] == '#') snprintf(buf, sizeof(buf), "key from the name, hash 0x%02X", c.hash);
            else snprintf(buf, sizeof(buf), "%u-byte key, hash 0x%02X", c.keyLen, c.hash);
            g.drawString(buf, static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 17));
        }
        const int16_t iy = static_cast<int16_t>(a.y + 42 + mt::channelCount() * kRowH + 4);
        g.setTextColor(noteAt_ ? theme::kWarning : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, noteAt_ ? note_ : "Add: #name for a hashtag channel, or a name and its key (hex or base64). Tap an "
                                         "added channel to select it for Remove.",
                      x, iy, static_cast<int16_t>(a.w - 24), kLineH);
        const Pair p = pair(a);
        draw::button(g, p.a, "Add", mt::channelCount() < mt::kMaxChannels);
        draw::button(g, p.b, "Remove", selected_ > 0);
    }

    bool tapChannels(int16_t tx, int16_t ty, const Rect& a) {
        const Pair p = pair(a);
        if (p.a.contains(tx, ty)) {
            if (mt::channelCount() < mt::kMaxChannels) {
                typing_ = Typing::Channel;
                kb_.open("#name, or name and key", "", 70);
            }
            return true;
        }
        if (p.b.contains(tx, ty)) {
            if (selected_ > 0 && mt::removeChannel(selected_)) note("Removed");
            selected_ = -1;
            return true;
        }
        for (int i = 1; i < mt::channelCount(); ++i) {
            const Rect rr = {static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + 42 + i * kRowH),
                             static_cast<int16_t>(a.w - 12), static_cast<int16_t>(kRowH - 3)};
            if (rr.contains(tx, ty)) {
                selected_ = selected_ == i ? -1 : i;
                return true;
            }
        }
        return false;
    }

    // ---- traffic ----

    void drawTraffic(Gfx& g, const Rect& a) {
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 24),
                         "Traffic", "Every packet heard, newest first", theme::kAccent);
        const Rect list = {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 40), static_cast<int16_t>(a.w - 16),
                           static_cast<int16_t>(a.h - 40 - 52)};
        const int16_t x = static_cast<int16_t>(list.x + 4);
        const int16_t w = static_cast<int16_t>(list.w - 8);
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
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
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "No MeshCore packets heard yet. Each one is counted here by kind and the latest are "
                             "listed.",
                          x, list.y, w, kLineH);
            canUp_ = canDown_ = false;
        } else {
            g.setTextColor(theme::kText);
            int16_t y = draw::wrapped(g, counts, x, list.y, w, kLineH);
            y = static_cast<int16_t>(y + 4);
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
        const Btns b = btns(a);
        draw::arrowButton(g, b.up, true, canUp_);
        draw::arrowButton(g, b.down, false, canDown_);
    }

    bool tapTraffic(int16_t tx, int16_t ty, const Rect& a) {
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

    // ---- typing ----

    void finishTyping(Keyboard::Result r) {
        const Typing t = typing_;
        typing_ = Typing::None;
        if (r != Keyboard::Result::Done || kb_.length() == 0) return;
        switch (t) {
        case Typing::Message:
            if (!mt::sendText(openPeer_ ? 0 : openChan_, openPeer_, kb_.text())) note("Not sent: the queue is full");
            scroll_ = 0;
            break;
        case Typing::Name: mt::setName(kb_.text()); break;
        case Typing::Channel:
            note(mt::addChannel(kb_.text()) ? "Added" : "Not added: use #name, or a name and a 16 or 32-byte key");
            break;
        default: break;
        }
    }

    void note(const char* text) {
        strlcpy(note_, text, sizeof(note_));
        noteAt_ = millis();
    }

    Keyboard kb_;
    Sub sub_ = Sub::None;
    Typing typing_ = Typing::None;
    uint8_t detailKey_[32] = {};
    uint32_t openPeer_ = 0;
    uint8_t openChan_ = 0;
    bool fromNode_ = false;
    int selected_ = -1;
    int scroll_ = 0;
    bool canUp_ = false;
    bool canDown_ = false;
    uint32_t seen_ = 0;
    uint32_t lastDrawMs_ = 0;
    char note_[72] = "";
    uint32_t noteAt_ = 0;
    uint32_t readKey_[kMaxConv] = {};
    uint32_t readSeq_[kMaxConv] = {};
    int readNext_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraMeshCoreScreen;
MANTIS_SCREEN(LoraMeshCoreScreen)

#endif  // MANTIS_HAS_DISPLAY
