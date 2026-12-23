// Mantis - screen "Meshtastic": the Meshtastic nodes heard and the public channel's chat, passively (the
// meshtastic tool; the SX1262 is on the C5, driven over the link). The node list shows every node heard,
// most recent first - its name when the public channel told it, else its id - with the signal, the hops,
// how long ago and, with both positions, the distance; a tap opens the node (hardware, role, position,
// battery, channel use). Chat shows the public channel's text messages. Preset cycles the Meshtastic modem
// presets (LongFast by default). Receive only. Sixth of the LoRa tools (see docs/tools/lora.md).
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
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

namespace mt = ::mantis::meshtool;
namespace ms = ::mantis::mesh;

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
    char buf[210];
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

class LoraMeshtasticScreen : public Screen {
public:
    const char* title() const override { return "Meshtastic"; }
    const char* subtitle() const override { return "Nodes and public chat"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 156; }

    void enter() override {
        view_ = View::Nodes;
        detail_ = 0;
        scroll_ = 0;
        mt::start();
    }
    void leave() override { mt::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (mt::changes() != seen_ || now - lastDrawMs_ >= 2000) {  // the ages move on their own
            seen_ = mt::changes();
            lastDrawMs_ = now;
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        if (detail_ != 0) {
            drawDetail(g, a);
            return;
        }
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 24);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        char buf[64];

        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(mt::presetName(), x, static_cast<int16_t>(a.y + 4));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        if (mt::freqHz()) snprintf(buf, sizeof(buf), "%.3f MHz", mt::freqHz() / 1000000.0);
        else strlcpy(buf, "-", sizeof(buf));
        g.drawString(buf, rx, static_cast<int16_t>(a.y + 6));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (mt::freqHz() == 0) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Not usable in the EU 868 band", sizeof(buf));
        } else if (!mt::radioUp()) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Starting the radio...", sizeof(buf));
        } else {
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "%d nodes, %lu packets (%lu public)", mt::nodeCount(),
                     static_cast<unsigned long>(mt::packets()), static_cast<unsigned long>(mt::readable()));
        }
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 26), bw);
        g.drawFastHLine(x, static_cast<int16_t>(a.y + 44), bw, theme::kSeparator);

        if (view_ == View::Nodes) drawNodes(g, a);
        else drawChat(g, a);

        const Btns b = btns(a);
        draw::arrowButton(g, b.up, true, canUp_);
        draw::arrowButton(g, b.down, false, canDown_);
        if (view_ == View::Nodes) snprintf(buf, sizeof(buf), "Chat %d", mt::chatCount());
        else strlcpy(buf, "Nodes", sizeof(buf));
        draw::button(g, b.view, buf, true);
        draw::button(g, b.preset, "Preset", true);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (detail_ != 0) {  // any tap leaves the detail view
            detail_ = 0;
            return true;
        }
        const Btns b = btns(a);
        // Nodes: scroll_ = rows hidden above (up goes back to the top). Chat: scroll_ = messages hidden
        // below (up shows older ones, down comes back to the newest).
        if (b.up.contains(tx, ty)) {
            if (canUp_) scroll_ += view_ == View::Chat ? 1 : -1;
            return true;
        }
        if (b.down.contains(tx, ty)) {
            if (canDown_) scroll_ += view_ == View::Chat ? -1 : 1;
            return true;
        }
        if (b.view.contains(tx, ty)) {
            view_ = view_ == View::Nodes ? View::Chat : View::Nodes;
            scroll_ = 0;
            return true;
        }
        if (b.preset.contains(tx, ty)) {
            mt::setPreset((mt::presetIdx() + 1) % ms::presetCount());
            return true;
        }
        if (view_ == View::Nodes) {
            const Rect list = listArea(a);
            for (int r = 0; r < rows(a); ++r) {
                const int i = scroll_ + r;
                if (i >= mt::nodeCount()) break;
                const Rect rr = {list.x, static_cast<int16_t>(list.y + r * kRowH), list.w, kRowH};
                if (rr.contains(tx, ty)) {
                    detail_ = mt::node(i).num;
                    return true;
                }
            }
        }
        return false;
    }

    bool buttons(uint8_t fired) override {
        if (detail_ != 0 && (fired & (hal::BtnBack | hal::BtnOk))) {
            detail_ = 0;
            return true;
        }
        return false;
    }
    bool back() override {
        if (detail_ == 0) return false;
        detail_ = 0;
        return true;
    }
    bool subView() const override { return detail_ != 0; }

private:
    enum class View : uint8_t { Nodes, Chat };

    struct Btns { Rect up, down, view, preset; };
    static Btns btns(const Rect& a) {
        const int16_t m = 8, gap = 6, bh = 40, arrow = 40;
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        const int16_t wide = static_cast<int16_t>((a.w - 2 * m - 2 * arrow - 3 * gap) / 2);
        Btns b;
        b.up = {static_cast<int16_t>(a.x + m), y, arrow, bh};
        b.down = {static_cast<int16_t>(a.x + m + arrow + gap), y, arrow, bh};
        b.view = {static_cast<int16_t>(a.x + m + 2 * (arrow + gap)), y, wide, bh};
        b.preset = {static_cast<int16_t>(a.x + m + 2 * (arrow + gap) + wide + gap), y, wide, bh};
        return b;
    }
    static Rect listArea(const Rect& a) {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 48), static_cast<int16_t>(a.w - 16),
                static_cast<int16_t>(a.h - 48 - 52)};
    }
    static int rows(const Rect& a) { return listArea(a).h / kRowH; }

    void drawNodes(Gfx& g, const Rect& a) {
        const Rect list = listArea(a);
        const int16_t x = static_cast<int16_t>(list.x + 4);
        const int16_t rx = static_cast<int16_t>(list.x + list.w - 4);
        const int16_t w = static_cast<int16_t>(list.w - 8);
        const int n = mt::nodeCount();
        if (scroll_ > (n > 0 ? n - 1 : 0)) scroll_ = n > 0 ? n - 1 : 0;
        if (n == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "Listening for Meshtastic nodes. Each node heard appears here; its name, position and "
                             "battery come from the public channel.",
                          x, list.y, w, kLineH);
            canUp_ = canDown_ = false;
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

    void drawChat(Gfx& g, const Rect& a) {
        const Rect list = listArea(a);
        const int16_t x = static_cast<int16_t>(list.x + 4);
        const int16_t w = static_cast<int16_t>(list.w - 8);
        const int16_t rx = static_cast<int16_t>(list.x + list.w - 4);
        const int n = mt::chatCount();
        g.setFont(theme::kFontSmall);
        if (n == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "No public messages heard yet.", x, list.y, w, kLineH);
            canUp_ = canDown_ = false;
            return;
        }
        // Newest at the bottom; scroll_ = messages hidden below.
        if (scroll_ > n - 1) scroll_ = n - 1;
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
            char head[56], name[40] = "?", sig[24];
            const mt::Node* nd = mt::findNode(c.from);
            if (nd) mt::nodeLabel(*nd, name, sizeof(name));
            snprintf(head, sizeof(head), "%s  %s%s", name, c.time, c.to == ms::kBroadcast ? "" : "  (direct)");
            snprintf(sig, sizeof(sig), "%d dBm", c.rssi);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.setTextColor(theme::kTextDim);
            g.drawString(sig, rx, bottom);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::fitted(g, head, x, bottom, static_cast<int16_t>(w - g.textWidth(sig) - 8));
            g.setTextColor(theme::kText);
            char line[210];
            for (int k = 0; k < lines; ++k) {
                const int m = lens[k] < static_cast<int>(sizeof(line)) - 1 ? lens[k] : static_cast<int>(sizeof(line)) - 1;
                memcpy(line, starts[k], m);
                line[m] = '\0';
                g.drawString(line, x, static_cast<int16_t>(bottom + kLineH * (1 + k)));
            }
        }
        canUp_ = more;          // older messages above
        canDown_ = scroll_ > 0;  // newer ones below
    }

    void drawDetail(Gfx& g, const Rect& a) {
        const mt::Node* nd = mt::findNode(detail_);
        if (nd == nullptr) {
            detail_ = 0;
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
            g.drawString(value, rx, y);
            y = static_cast<int16_t>(y + 18);
        };
        snprintf(buf, sizeof(buf), "!%08lx", static_cast<unsigned long>(nd->num));
        row("Id", buf);
        if (nd->hasUser) {
            row("Short name", nd->shortName[0] ? nd->shortName : "-");
            const char* hw = ms::hwModelName(nd->hwModel);
            if (hw[0]) snprintf(buf, sizeof(buf), "%s", hw);
            else snprintf(buf, sizeof(buf), "model %lu", static_cast<unsigned long>(nd->hwModel));
            row("Hardware", buf);
            const char* role = ms::roleName(nd->role);
            row("Role", role[0] ? role : "-");
        }
        snprintf(buf, sizeof(buf), "%d dBm, SNR %d", nd->rssi, nd->snr);
        row("Signal", buf);
        char age[8];
        ageText(nd->lastMs, age, sizeof(age));
        snprintf(buf, sizeof(buf), "%s ago, %u hop%s", age, nd->hops, nd->hops == 1 ? "" : "s");
        row("Heard", buf);
        snprintf(buf, sizeof(buf), "0x%02X%s, %lu packets", nd->channel, nd->readable ? " public" : " private",
                 static_cast<unsigned long>(nd->packets));
        row("Channel", buf);
        if (nd->hasPos) {
            snprintf(buf, sizeof(buf), "%.5f, %.5f", nd->latI / 1e7, nd->lonI / 1e7);
            row("Position", buf);
            const int32_t d = mt::distanceM(*nd);
            if (d >= 0) {
                char dist[16];
                distText(d, dist, sizeof(dist));
                snprintf(buf, sizeof(buf), "%s%s", dist,
                         (nd->precisionBits && nd->precisionBits < 32) ? " (approx.)" : "");
                row("Distance", buf);
            } else {
                row("Distance", "no GPS fix here");
            }
        }
        if (nd->hasMetrics) {
            if (nd->battery > 100) strlcpy(buf, "external power", sizeof(buf));
            else snprintf(buf, sizeof(buf), "%lu %%, %.2f V", static_cast<unsigned long>(nd->battery), nd->voltage);
            row("Battery", buf);
            snprintf(buf, sizeof(buf), "%.1f %% (tx %.1f %%)", nd->channelUtil, nd->airUtilTx);
            row("Channel use", buf);
        }
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Tap to go back", x, static_cast<int16_t>(a.y + a.h - 20));
    }

    View view_ = View::Nodes;
    uint32_t detail_ = 0;   // the node shown in detail (its number), 0 = the list
    int scroll_ = 0;
    bool canUp_ = false;
    bool canDown_ = false;
    uint32_t seen_ = 0;
    uint32_t lastDrawMs_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraMeshtasticScreen;
MANTIS_SCREEN(LoraMeshtasticScreen)

#endif  // MANTIS_HAS_DISPLAY
