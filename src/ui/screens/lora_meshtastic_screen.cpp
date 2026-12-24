// Mantis - screen "Meshtastic": a Meshtastic node on the device (the meshtastic tool; the SX1262 is on the
// C5, driven over the link). Nodes lists every node heard, most recent first - its name when the public
// channel told it, else its id - with the signal, the hops, how long ago and, with both positions, the
// distance; a tap opens the node, with Message (a direct message) and Get key. Chats lists the
// conversations - the channels and the direct messages - with what is new; a conversation shows the
// messages as cards (the shared chat look, ui/chat.h) and a compose bar that opens the keyboard. Setup sets
// this node's names, the preset, the position it shares, the transmit power and your own channels.
// Seventh of the LoRa tools in the menu (see docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "mantis_meshtastic.h"
#include "tools/meshtastic/meshtastic.h"
#include "ui/chat.h"
#include "ui/draw.h"
#include "ui/keyboard.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

namespace mt = ::mantis::meshtool;
namespace ms = ::mantis::mesh;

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

// A conversation: a channel (peer 0) or the direct messages with one node.
struct Conv {
    uint32_t peer = 0;
    uint8_t chan = 0;
    int last = -1;        // index of its newest line in the chat
    uint32_t lastSeq = 0;
    int unread = 0;
};

bool lineIn(const mt::ChatLine& c, uint32_t peer, uint8_t chan) {
    return peer ? c.peer == peer : (c.peer == 0 && c.channel == chan);
}

class LoraMeshtasticScreen : public Screen {
public:
    const char* title() const override { return "Meshtastic"; }
    const char* subtitle() const override { return "Nodes and chat"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 153; }

    void enter() override {
        sub_ = Sub::None;
        typing_ = Typing::None;
        scroll_ = 0;
        mt::start();
    }
    void leave() override { mt::stop(); }

    bool update() override {
        if (typing_ != Typing::None) return false;  // the keyboard redraws on its own keys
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
        case Sub::Channels: sub_ = Sub::Setup; break;
        default: sub_ = Sub::None; break;
        }
        scroll_ = 0;
        return true;
    }
    bool subView() const override { return sub_ != Sub::None || typing_ != Typing::None; }

private:
    enum class Sub : uint8_t { None, Detail, Chats, Thread, Setup, Channels };
    enum class Typing : uint8_t { None, Message, LongName, ShortName, Channel };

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
                if (lineIn(c, out[j].peer, out[j].chan) && (c.peer != 0 || out[j].peer == 0)) {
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
            out[k].lastSeq = c.seq;
            if (!c.mine && c.seq > readSeq(out[k].peer, out[k].chan)) ++out[k].unread;
        }
        if (openPeer_ && n < kMaxConv) {  // the open direct conversation, even before its first message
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
        if (peer) mt::numLabel(peer, out, static_cast<unsigned>(n));
        else snprintf(out, n, "%s", chan < mt::channelCount() ? mt::channelName(chan) : "?");
    }

    // ---- main: the nodes ----

    void drawMain(Gfx& g, const Rect& a) {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 24);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        char buf[64];
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        if (mt::freqHz()) snprintf(buf, sizeof(buf), "%.3f MHz", mt::freqHz() / 1000000.0);
        else strlcpy(buf, "-", sizeof(buf));
        g.drawString(buf, rx, static_cast<int16_t>(a.y + 6));
        const int16_t fw = static_cast<int16_t>(g.textWidth(buf) + 8);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, mt::presetName(), x, static_cast<int16_t>(a.y + 4), static_cast<int16_t>(bw - fw));
        g.setFont(theme::kFontSmall);
        if (mt::freqHz() == 0) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Not usable in the EU 868 band", sizeof(buf));
        } else if (!mt::radioUp()) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Starting the radio...", sizeof(buf));
        } else {
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "%s  %d nodes, %lu packets", mt::myShortName(), mt::nodeCount(),
                     static_cast<unsigned long>(mt::packets()));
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
            draw::wrapped(g, "Listening for Meshtastic nodes. This node announces itself; the others appear here "
                             "as they are heard.",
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
            g.setTextColor(nd.hasUser ? theme::kAccent : theme::kText);
            mt::nodeLabel(nd, buf, sizeof(buf));
            draw::fitted(g, buf, x, static_cast<int16_t>(y + 2), static_cast<int16_t>(w - sw));
            ageText(nd.lastMs, age, sizeof(age));
            const int32_t d = mt::distanceM(nd);
            if (d >= 0) distText(d, dist, sizeof(dist));
            else dist[0] = '\0';
            if (nd.readable || nd.hasUser)
                snprintf(buf, sizeof(buf), "%u hop%s  %s ago  %s", nd.hops, nd.hops == 1 ? "" : "s", age, dist);
            else
                snprintf(buf, sizeof(buf), "private ch 0x%02X  %u hop%s  %s ago", nd.channel, nd.hops,
                         nd.hops == 1 ? "" : "s", age);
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
                detail_ = mt::node(i).num;
                sub_ = Sub::Detail;
                return true;
            }
        }
        return false;
    }

    // ---- a node ----

    void drawDetail(Gfx& g, const Rect& a) {
        const mt::Node* nd = mt::findNode(detail_);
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
            g.drawString(value, rx, y);
            y = static_cast<int16_t>(y + 17);
        };
        snprintf(buf, sizeof(buf), "!%08lx%s", static_cast<unsigned long>(nd->num), nd->hasKey ? ", key known" : "");
        row("Id", buf);
        if (nd->hasUser) {
            const char* hw = ms::hwModelName(nd->hwModel);
            if (hw[0]) snprintf(buf, sizeof(buf), "%s, %s", nd->shortName, hw);
            else snprintf(buf, sizeof(buf), "%s, model %lu", nd->shortName, static_cast<unsigned long>(nd->hwModel));
            row("Short, hardware", buf);
            const char* role = ms::roleName(nd->role);
            row("Role", role[0] ? role : "-");
        }
        snprintf(buf, sizeof(buf), "%d dBm, SNR %d", nd->rssi, nd->snr);
        row("Signal", buf);
        char age[8];
        ageText(nd->lastMs, age, sizeof(age));
        snprintf(buf, sizeof(buf), "%s ago, %u hop%s", age, nd->hops, nd->hops == 1 ? "" : "s");
        row("Heard", buf);
        if (nd->hasPos) {
            snprintf(buf, sizeof(buf), "%.5f, %.5f", nd->latI / 1e7, nd->lonI / 1e7);
            row("Position", buf);
            const int32_t d = mt::distanceM(*nd);
            if (d >= 0) {
                char dist[16];
                distText(d, dist, sizeof(dist));
                snprintf(buf, sizeof(buf), "%s%s", dist, (nd->precisionBits && nd->precisionBits < 32) ? " (approx.)" : "");
                row("Distance", buf);
            }
        }
        if (nd->hasMetrics) {
            if (nd->battery > 100) strlcpy(buf, "external power", sizeof(buf));
            else snprintf(buf, sizeof(buf), "%lu %%, %.2f V", static_cast<unsigned long>(nd->battery), nd->voltage);
            row("Battery", buf);
        }
        if (noteAt_) {
            g.setTextColor(theme::kWarning);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::fitted(g, note_, x, y, static_cast<int16_t>(a.w - 24));
        }
        const Pair p = pair(a);
        draw::button(g, p.a, "Message", true);
        draw::button(g, p.b, "Get key", !nd->hasKey);
    }

    bool tapDetail(int16_t tx, int16_t ty, const Rect& a) {
        const Pair p = pair(a);
        if (p.a.contains(tx, ty)) {
            openThread(detail_, 0, true);
            return true;
        }
        if (p.b.contains(tx, ty)) {
            const mt::Node* nd = mt::findNode(detail_);
            if (nd && !nd->hasKey) {
                mt::requestKey(detail_);
                note("Asked for its key");
            }
            return true;
        }
        return false;
    }

    // ---- the conversations ----

    void drawChats(Gfx& g, const Rect& a) {
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 24),
                         "Chats", "Channels and direct messages", theme::kAccent);
        Conv convs[kMaxConv];
        const int n = buildConvs(convs);
        const Rect list = {static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + 40), static_cast<int16_t>(a.w - 12),
                           static_cast<int16_t>(a.h - 40 - 52)};
        const int vis = list.h / kConvH;
        if (scroll_ > (n > vis ? n - vis : 0)) scroll_ = n > vis ? n - vis : 0;
        if (scroll_ < 0) scroll_ = 0;
        char title[48], preview[96];
        for (int r = 0; r < vis; ++r) {
            const int i = scroll_ + r;
            if (i >= n) break;
            const Conv& c = convs[i];
            convTitle(c.peer, c.chan, title, sizeof(title));
            const char* when = "";
            if (c.last >= 0) {
                const mt::ChatLine& l = mt::chat(c.last);
                char who[40];
                if (l.mine) strlcpy(who, "You", sizeof(who));
                else mt::numLabel(l.from, who, sizeof(who));
                snprintf(preview, sizeof(preview), "%s: %s", who, l.text);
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
        const Rect list = {static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + 40), static_cast<int16_t>(a.w - 12),
                           static_cast<int16_t>(a.h - 40 - 52)};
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
        char names[4][40];
        char status[4][40];
        int slot = 0;
    };

    static void cardFor(int i, chat::Card& c, void* vctx) {
        ThreadCtx& t = *static_cast<ThreadCtx*>(vctx);
        const mt::ChatLine& l = mt::chat(t.idx[i]);
        char* name = t.names[t.slot];
        char* status = t.status[t.slot];
        t.slot = (t.slot + 1) % 4;
        mt::numLabel(l.from, name, 40);
        c.name = name;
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
            case mt::Sent::Delivered: snprintf(status, 40, "delivered  %d dBm", l.ackRssi); break;
            case mt::Sent::Failed: strlcpy(status, "not delivered", 40); break;
            case mt::Sent::NoKey: strlcpy(status, "not sent: its key is unknown", 40); break;
            default: status[0] = '\0'; break;
            }
            c.status = status;
            c.statusColor = l.state == mt::Sent::Delivered || l.state == mt::Sent::Relayed ? theme::kAccent
                            : l.state == mt::Sent::Failed                                 ? theme::kError
                            : l.state == mt::Sent::NoKey                                  ? theme::kWarning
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
        char title[48], subtitle[64];
        convTitle(openPeer_, openChan_, title, sizeof(title));
        if (openPeer_) {
            strlcpy(subtitle, mt::keyKnown(openPeer_) ? "Direct, encrypted" : "Direct, key not known yet", sizeof(subtitle));
        } else {
            strlcpy(subtitle, openChan_ == 0 ? "Public channel" : "Your channel", sizeof(subtitle));
        }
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
        chat::drawComposer(g, composer(a), noteAt_ ? note_ : "Type a message...", mt::running());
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
            typing_ = Typing::Message;
            kb_.open(openPeer_ ? "Direct message" : "Message to the channel", "", 128);
            return true;
        }
        return false;
    }

    // ---- setup ----

    int setupRows() const { return 6; }
    void drawSetup(Gfx& g, const Rect& a) {
        char sub[64];
        if (noteAt_) strlcpy(sub, note_, sizeof(sub));
        else
            snprintf(sub, sizeof(sub), "!%08lx, %s; tap a line", static_cast<unsigned long>(mt::myNum()),
                     mt::myPublicKey() ? "key pair ready" : "no key pair");
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 24),
                         "Setup", sub, theme::kAccent);
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        char buf[48];
        for (int r = 0; r < setupRows(); ++r) {
            const int16_t y = static_cast<int16_t>(a.y + 42 + r * kSetH);
            const Rect rr = {static_cast<int16_t>(a.x + 6), y, static_cast<int16_t>(a.w - 12), static_cast<int16_t>(kSetH - 3)};
            draw::addControl(rr);
            g.fillRoundRect(rr.x, rr.y, rr.w, rr.h, 6, theme::kPanel);
            const char* label = "";
            switch (r) {
            case 0: label = "Name"; strlcpy(buf, mt::myLongName(), sizeof(buf)); break;
            case 1: label = "Short name"; strlcpy(buf, mt::myShortName(), sizeof(buf)); break;
            case 2: label = "Preset"; strlcpy(buf, mt::presetName(), sizeof(buf)); break;
            case 3:
                label = "Position";
                strlcpy(buf, mt::positionBits() == 0 ? "not shared" : mt::positionBits() >= 32 ? "precise" : "rounded (~3 km)",
                        sizeof(buf));
                break;
            case 4: label = "Power"; snprintf(buf, sizeof(buf), "%d dBm", mt::txDbm()); break;
            default:
                label = "Your channels";
                snprintf(buf, sizeof(buf), "%d", mt::channelCount() - 1);
                break;
            }
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            g.drawString(label, static_cast<int16_t>(x + 2), static_cast<int16_t>(y + rr.h / 2));
            const int16_t lw = static_cast<int16_t>(g.textWidth(label) + 12);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            if (g.textWidth(buf) > rx - x - lw - 6) {
                g.setTextDatum(lgfx::textdatum_t::middle_left);
                draw::fitted(g, buf, static_cast<int16_t>(x + lw), static_cast<int16_t>(y + rr.h / 2),
                             static_cast<int16_t>(rx - x - lw - 6));
            } else {
                g.drawString(buf, static_cast<int16_t>(rx - 4), static_cast<int16_t>(y + rr.h / 2));
            }
        }
        const Pair p = pair(a);
        draw::button(g, p.b, "Announce", mt::running());
    }

    bool tapSetup(int16_t tx, int16_t ty, const Rect& a) {
        const Pair p = pair(a);
        if (p.b.contains(tx, ty)) {
            mt::announce();
            note("Node info sent");
            return true;
        }
        for (int r = 0; r < setupRows(); ++r) {
            const Rect rr = {static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + 42 + r * kSetH),
                             static_cast<int16_t>(a.w - 12), static_cast<int16_t>(kSetH - 3)};
            if (!rr.contains(tx, ty)) continue;
            switch (r) {
            case 0:
                typing_ = Typing::LongName;
                kb_.open("This node's name", mt::myLongName(), 36);
                break;
            case 1:
                typing_ = Typing::ShortName;
                kb_.open("Short name (up to 4)", mt::myShortName(), 4);
                break;
            case 2: mt::setPreset((mt::presetIdx() + 1) % ms::presetCount()); break;
            case 3:
                mt::setPositionBits(mt::positionBits() == 0 ? 13 : mt::positionBits() < 32 ? 32 : 0);
                break;
            case 4: {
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
            default:
                sub_ = Sub::Channels;
                selected_ = -1;
                break;
            }
            return true;
        }
        return false;
    }

    // ---- your channels ----

    void drawChannels(Gfx& g, const Rect& a) {
        chat::drawHeader(g, static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + 4), static_cast<int16_t>(a.w - 24),
                         "Channels", "On the preset's frequency", theme::kAccent);
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        char buf[48];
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
            draw::fitted(g, mt::channelName(i), static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2),
                         static_cast<int16_t>(a.w - 100));
            g.setTextDatum(lgfx::textdatum_t::top_right);
            snprintf(buf, sizeof(buf), "%lu msg", static_cast<unsigned long>(c.messages));
            g.drawString(buf, static_cast<int16_t>(rx - 4), static_cast<int16_t>(y + 2));
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kTextDim);
            if (i == 0) snprintf(buf, sizeof(buf), "public, default key, hash 0x%02X", c.hash);
            else snprintf(buf, sizeof(buf), "%u-byte key, hash 0x%02X", c.keyLen, c.hash);
            g.drawString(buf, static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 17));
        }
        const int16_t iy = static_cast<int16_t>(a.y + 42 + mt::channelCount() * kRowH + 4);
        g.setTextColor(noteAt_ ? theme::kWarning : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, noteAt_ ? note_ : "Add: a name (the default key) or a name and its key (base64 or hex). Tap one "
                                         "of yours to select it for Remove.",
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
                kb_.open("Name, or name and key", "", 60);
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
        case Typing::LongName: mt::setNames(kb_.text(), nullptr); break;
        case Typing::ShortName: mt::setNames(nullptr, kb_.text()); break;
        case Typing::Channel:
            note(mt::addChannel(kb_.text()) ? "Added" : "Not added: a name, then a key in base64 or hex");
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
    uint32_t detail_ = 0;      // the node shown in detail
    uint32_t openPeer_ = 0;    // the open conversation: a node (direct) ...
    uint8_t openChan_ = 0;     // ... or a channel
    bool fromNode_ = false;    // opened from a node's page: back returns there
    int selected_ = -1;
    int scroll_ = 0;
    bool canUp_ = false;
    bool canDown_ = false;
    uint32_t seen_ = 0;
    uint32_t lastDrawMs_ = 0;
    char note_[64] = "";
    uint32_t noteAt_ = 0;
    uint32_t readKey_[kMaxConv] = {};
    uint32_t readSeq_[kMaxConv] = {};
    int readNext_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraMeshtasticScreen;
MANTIS_SCREEN(LoraMeshtasticScreen)

#endif  // MANTIS_HAS_DISPLAY
