// Mantis - screen "Scanner": the LoRa Scanner (the lorascan tool; the SX1262 is on the C5, driven over the
// link). It visits the frequencies of the known LoRa networks of a region in turn and sweeps the spreading
// factors at each. The main page lists them, those with activity first: the frequency and bandwidth, a
// cell per SF (green = a packet decoded with the network's sync word, amber = LoRa seen, its code unknown),
// the signal, how long ago and which network it is. A tap opens one: what each SF showed, and a button that
// opens the tool for that network on those settings (Meshtastic, MeshCore, Reticulum, Messaging) or the
// Sniffer. Plan switches the region (EU 868, US 915, EU 433). Receive only (see docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "mantis_lora_scan.h"
#include "tools/link/link.h"
#include "tools/loramsg/loramsg.h"
#include "tools/lorascan/lorascan.h"
#include "tools/meshcore/meshcore.h"
#include "tools/meshtastic/meshtastic.h"
#include "tools/reticulum/reticulum.h"
#include "ui/draw.h"
#include "ui/lora_tune.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/ui.h"  // openScreenTitled - open the tool of a network found

namespace mantis::ui {

namespace {

namespace lst = ::mantis::lorascantool;
namespace ls = ::mantis::lorascan;

constexpr int16_t kRowH = 36;

void ageText(uint32_t ms, char* out, size_t n) {
    const uint32_t s = (millis() - ms) / 1000;
    if (s < 60) snprintf(out, n, "%lus", static_cast<unsigned long>(s));
    else if (s < 3600) snprintf(out, n, "%lum", static_cast<unsigned long>(s / 60));
    else snprintf(out, n, "%luh", static_cast<unsigned long>(s / 3600));
}

const char* planShort(uint8_t plan) {  // for the Plan button
    switch (plan) {
    case ls::PlanUs915: return "US915";
    case ls::PlanEu433: return "EU433";
    default: return "EU868";
    }
}

void bwText(uint32_t hz, char* out, size_t n) {
    if (hz % 1000 == 0) snprintf(out, n, "%lu kHz", static_cast<unsigned long>(hz / 1000));
    else snprintf(out, n, "%.1f kHz", hz / 1000.0);
}

// Where a finding leads: the tool of its network, on its settings, or the Sniffer.
enum class Go : uint8_t { Sniffer, Meshtastic, MeshCore, Reticulum, Messaging };

Go goFor(const lst::Finding& f) {
    if (!f.decoded || f.nKnown == 0) return Go::Sniffer;
    const ls::Known& k = f.known[0];
    const bool eu = lst::plan() == ls::PlanEu868;  // those tools' presets are the EU ones
    switch (k.net) {
    case ls::NetMeshtastic: return eu && k.preset >= 0 ? Go::Meshtastic : Go::Sniffer;
    case ls::NetMeshCore: return eu && k.preset >= 0 ? Go::MeshCore : Go::Sniffer;
    case ls::NetReticulum: return Go::Reticulum;
    case ls::NetMantis: return k.preset >= 0 ? Go::Messaging : Go::Sniffer;
    default: return Go::Sniffer;
    }
}

const char* goLabel(Go g) {
    switch (g) {
    case Go::Meshtastic: return "Open Meshtastic";
    case Go::MeshCore: return "Open MeshCore";
    case Go::Reticulum: return "Open Reticulum";
    case Go::Messaging: return "Open Messaging";
    default: return "Open in the Sniffer";
    }
}

class LoraScannerScreen : public Screen {
public:
    const char* title() const override { return "Scanner"; }
    const char* subtitle() const override { return "Find networks on the air"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 152; }

    void enter() override {
        detail_ = -1;
        scroll_ = 0;
        lst::start();
    }
    void leave() override { lst::stop(); }

    bool update() override {
        const uint32_t now = millis();
        // The progress bar moves: redraw a few times a second, and at once when a result changes.
        if (lst::changes() != seen_ || now - lastDrawMs_ >= 500) {
            seen_ = lst::changes();
            lastDrawMs_ = now;
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        if (detail_ >= 0) drawDetail(g, a);
        else drawMain(g, a);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (detail_ >= 0) {
            if (wideBtn(a).contains(tx, ty)) {
                open(detail_);
                return true;
            }
            return false;
        }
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
            lst::setPlan(static_cast<uint8_t>((lst::plan() + 1) % ls::PlanCount));
            scroll_ = 0;
            return true;
        }
        if (b.b.contains(tx, ty)) {
            lst::clear();
            scroll_ = 0;
            return true;
        }
        const Rect list = listArea(a);
        int order[ls::kMaxTargets];
        const int n = lst::ordered(order, ls::kMaxTargets);
        for (int r = 0; r < list.h / kRowH; ++r) {
            const int k = scroll_ + r;
            if (k >= n) break;
            const Rect rr = {list.x, static_cast<int16_t>(list.y + r * kRowH), list.w, kRowH};
            if (rr.contains(tx, ty)) {
                detail_ = order[k];
                return true;
            }
        }
        return false;
    }

    bool back() override {
        if (detail_ < 0) return false;
        detail_ = -1;
        return true;
    }
    bool subView() const override { return detail_ >= 0; }

private:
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
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + a.h - 46), static_cast<int16_t>(a.w - 16),
                40};
    }
    static Rect listArea(const Rect& a) {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + 50), static_cast<int16_t>(a.w - 16),
                static_cast<int16_t>(a.h - 50 - 52)};
    }

    // ---- main: the targets ----

    void drawMain(Gfx& g, const Rect& a) {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t bw = static_cast<int16_t>(a.w - 24);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        char buf[64], bwt[12];
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        const int act = lst::activeCount();
        snprintf(buf, sizeof(buf), "round %lu, %d active", static_cast<unsigned long>(lst::rounds() + 1), act);
        g.drawString(buf, rx, static_cast<int16_t>(a.y + 6));
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(ls::planName(lst::plan()), x, static_cast<int16_t>(a.y + 4));

        // What is being listened to now, and how far the visit is.
        g.setFont(theme::kFontSmall);
        const int cur = lst::current();
        if (!c5::available()) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "The C5 is not connected", sizeof(buf));
        } else if (cur < 0 || !lst::radioUp()) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, "Starting the radio...", sizeof(buf));
        } else {
            const ls::Target& t = lst::target(cur);
            bwText(t.bwHz, bwt, sizeof(bwt));
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "%.3f MHz, %s, sync %02X", t.freqHz / 1e6, bwt, lst::currentSync());
        }
        draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 24), bw);
        const int16_t py = static_cast<int16_t>(a.y + 42);
        g.drawFastHLine(x, static_cast<int16_t>(py + 1), bw, theme::kSeparator);
        const int pct = lst::progressPct();
        if (pct > 0) g.fillRect(x, py, static_cast<int16_t>(bw * pct / 100), 3, theme::kAccent);

        drawTargets(g, a);
        const Btns b = btns(a);
        draw::arrowButton(g, b.up, true, canUp_);
        draw::arrowButton(g, b.down, false, canDown_);
        draw::button(g, b.a, planShort(lst::plan()), true);
        draw::button(g, b.b, "Clear", true);
    }

    // One cell per SF: green = decoded, amber = seen, outlined = nothing; the cells say "7".."12".
    static void sfCells(Gfx& g, const lst::Result& r, int16_t x, int16_t y) {
        g.setFont(theme::kFontTiny);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        char d[4];
        for (int s = 0; s < lst::kSfN; ++s) {
            const int16_t cx = static_cast<int16_t>(x + s * 15);
            const bool seen = r.sf[s].seen > 0, dec = r.sf[s].decoded > 0;
            const uint16_t col = dec ? theme::kAccent : seen ? theme::kWarning : theme::kSeparator;
            if (seen) g.fillRoundRect(cx, y, 13, 12, 2, col);
            else g.drawRoundRect(cx, y, 13, 12, 2, col);
            g.setTextColor(seen ? theme::kBackground : theme::kTextFaint);
            snprintf(d, sizeof(d), "%d", 7 + s);
            g.drawString(d, static_cast<int16_t>(cx + 7), static_cast<int16_t>(y + 6));
        }
        g.setTextDatum(lgfx::textdatum_t::top_left);
    }

    void drawTargets(Gfx& g, const Rect& a) {
        const Rect list = listArea(a);
        const int16_t x = static_cast<int16_t>(list.x + 4);
        const int16_t rx = static_cast<int16_t>(list.x + list.w - 4);
        const int16_t w = static_cast<int16_t>(list.w - 8);
        int order[ls::kMaxTargets];
        const int n = lst::ordered(order, ls::kMaxTargets);
        const int vis = list.h / kRowH;
        if (scroll_ > n - vis) scroll_ = n - vis;
        if (scroll_ < 0) scroll_ = 0;
        char buf[64], bwt[12], age[8];
        for (int r = 0; r < vis; ++r) {
            const int k = scroll_ + r;
            if (k >= n) break;
            const int i = order[k];
            const ls::Target& t = lst::target(i);
            const lst::Result& res = lst::result(i);
            const lst::Finding f = lst::finding(i);
            const int16_t y = static_cast<int16_t>(list.y + r * kRowH);
            draw::addControl({list.x, y, list.w, kRowH});
            if (i == lst::current()) g.fillRect(list.x, static_cast<int16_t>(y + 3), 2, kRowH - 7, theme::kAccent);
            // Line 1: frequency, bandwidth; the signal and how long ago, on the right.
            g.setFont(theme::kFontSmall);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            int16_t sw = 0;
            if (f.any) {
                ageText(res.lastMs, age, sizeof(age));
                const int8_t rssi = res.sf[f.sf - 7].rssi;
                if (rssi < 0) snprintf(buf, sizeof(buf), "%d dBm  %s", rssi, age);
                else snprintf(buf, sizeof(buf), "%s ago", age);
                g.setTextColor(theme::kText);
                g.drawString(buf, rx, static_cast<int16_t>(y + 2));
                sw = static_cast<int16_t>(g.textWidth(buf) + 8);
            }
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(f.decoded         ? theme::kAccent
                           : f.likely >= 0 ? theme::kTextDim
                           : f.any         ? theme::kWarning
                                           : theme::kText);
            bwText(t.bwHz, bwt, sizeof(bwt));
            snprintf(buf, sizeof(buf), "%.3f  %s", t.freqHz / 1e6, bwt);
            draw::fitted(g, buf, x, static_cast<int16_t>(y + 2), static_cast<int16_t>(w - sw));
            // Line 2: the SF cells, then what it is.
            sfCells(g, res, x, static_cast<int16_t>(y + 19));
            lst::describe(i, f, buf, sizeof(buf));
            g.setFont(theme::kFontSmall);
            g.setTextColor(f.any && f.likely < 0 ? theme::kText : theme::kTextDim);
            const int16_t dx = static_cast<int16_t>(x + 6 * 15 + 4);
            draw::fitted(g, buf, dx, static_cast<int16_t>(y + 18), static_cast<int16_t>(rx - dx));
            g.drawFastHLine(list.x, static_cast<int16_t>(y + kRowH - 1), list.w, theme::kSeparator);
        }
        canUp_ = scroll_ > 0;
        canDown_ = scroll_ + vis < n;
    }

    // ---- a target ----

    void drawDetail(Gfx& g, const Rect& a) {
        const int i = detail_;
        const ls::Target& t = lst::target(i);
        const lst::Result& r = lst::result(i);
        const lst::Finding f = lst::finding(i);
        const int16_t x = static_cast<int16_t>(a.x + 12);
        const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
        char buf[64], val[48];
        int16_t y = static_cast<int16_t>(a.y + 4);
        g.setFont(theme::kFontBold);
        g.setTextColor(f.decoded ? theme::kAccent : (f.any && f.likely < 0) ? theme::kWarning : theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        snprintf(buf, sizeof(buf), "%.3f MHz", t.freqHz / 1e6);
        g.drawString(buf, x, y);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        bwText(t.bwHz, val, sizeof(val));
        g.drawString(val, rx, static_cast<int16_t>(y + 3));
        y = static_cast<int16_t>(y + 24);
        auto row = [&](const char* label, const char* value, uint16_t color) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(label, x, y);
            const int16_t lw = static_cast<int16_t>(g.textWidth(label) + 10);
            g.setTextColor(color);
            if (g.textWidth(value) > rx - x - lw) {
                draw::fitted(g, value, static_cast<int16_t>(x + lw), y, static_cast<int16_t>(rx - x - lw));
            } else {
                g.setTextDatum(lgfx::textdatum_t::top_right);
                g.drawString(value, rx, y);
            }
            y = static_cast<int16_t>(y + 16);
        };
        row("Used by", t.label, theme::kText);
        if (t.nSync > 1)
            snprintf(val, sizeof(val), "%lu (sync 0x%02X, 0x%02X)", static_cast<unsigned long>(r.visits), t.sync[0],
                     t.sync[1]);
        else
            snprintf(val, sizeof(val), "%lu (sync 0x%02X)", static_cast<unsigned long>(r.visits), t.sync[0]);
        row("Visits", val, theme::kText);
        if (r.lastMs) {
            char age[8];
            ageText(r.lastMs, age, sizeof(age));
            snprintf(val, sizeof(val), "%s ago", age);
        } else {
            strlcpy(val, "none yet", sizeof(val));
        }
        row("Last activity", val, theme::kText);
        if (r.peak < 0) snprintf(val, sizeof(val), "%d dBm", r.peak);
        else strlcpy(val, "-", sizeof(val));
        row("Strongest signal", val, theme::kText);

        // The SFs: visits that saw LoRa there, of those with a packet decoded, the signal, how long ago.
        y = static_cast<int16_t>(y + 2);
        g.drawFastHLine(x, y, static_cast<int16_t>(rx - x), theme::kSeparator);
        y = static_cast<int16_t>(y + 4);
        const int16_t cSeen = static_cast<int16_t>(x + 70), cRead = static_cast<int16_t>(x + 112),
                      cSig = static_cast<int16_t>(x + 170);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("SF", x, y);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString("seen", cSeen, y);
        g.drawString("read", cRead, y);
        g.drawString("signal", cSig, y);
        g.drawString("last", rx, y);
        y = static_cast<int16_t>(y + 15);
        for (int s = 0; s < lst::kSfN; ++s) {
            const lst::SfStat& st = r.sf[s];
            const uint16_t col = st.decoded ? theme::kAccent : st.seen ? theme::kWarning : theme::kTextFaint;
            g.setTextColor(col);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            snprintf(buf, sizeof(buf), "SF%d", 7 + s);
            g.drawString(buf, x, y);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            snprintf(buf, sizeof(buf), "%u", st.seen);
            g.drawString(buf, cSeen, y);
            snprintf(buf, sizeof(buf), "%u", st.decoded);
            g.drawString(buf, cRead, y);
            if (st.rssi < 0) snprintf(buf, sizeof(buf), "%d", st.rssi);
            else strlcpy(buf, "-", sizeof(buf));
            g.drawString(buf, cSig, y);
            if (st.lastMs) ageText(st.lastMs, buf, sizeof(buf));
            else strlcpy(buf, "-", sizeof(buf));
            g.drawString(buf, rx, y);
            y = static_cast<int16_t>(y + 15);
        }

        y = static_cast<int16_t>(y + 4);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (f.likely >= 0) {
            const ls::Target& o = lst::target(f.likely);
            bwText(o.bwHz, val, sizeof(val));
            snprintf(buf, sizeof(buf), "Likely %.3f MHz, %s", o.freqHz / 1e6, val);
            g.setTextColor(theme::kTextDim);
        } else if (f.any) {
            lst::describe(i, f, buf, sizeof(buf));
            g.setTextColor(f.decoded ? theme::kAccent : theme::kWarning);
        } else {
            strlcpy(buf, "Nothing heard here yet", sizeof(buf));
            g.setTextColor(theme::kTextDim);
        }
        draw::fitted(g, buf, x, y, static_cast<int16_t>(rx - x));
        const lst::Finding to = f.likely >= 0 ? lst::finding(f.likely) : f;  // where the button leads
        draw::button(g, wideBtn(a), goLabel(goFor(to)), true);
    }

    // Open what a target leads to: its network's tool on that preset, or the Sniffer on its settings. A
    // finding that is likely a neighbour's signal leads where that signal decoded.
    void open(int i) {
        const lst::Finding first = lst::finding(i);
        if (first.likely >= 0) i = first.likely;
        const ls::Target& t = lst::target(i);
        const lst::Finding f = lst::finding(i);
        const Go go = goFor(f);
        if (go == Go::Meshtastic) {
            ::mantis::meshtool::setPreset(f.known[0].preset);
            openScreenTitled("Meshtastic");
            return;
        }
        if (go == Go::MeshCore) {
            ::mantis::meshcoretool::setPreset(f.known[0].preset);
            openScreenTitled("MeshCore");
            return;
        }
        if (go == Go::Reticulum) {
            ::mantis::reticulumtool::Params p;
            p.freqHz = t.freqHz;
            p.bwHz = t.bwHz;
            p.sf = f.sf;
            p.cr = 5;
            ::mantis::reticulumtool::setParams(p);
            openScreenTitled("Reticulum");
            return;
        }
        if (go == Go::Messaging) {
            ::mantis::messaging::setFreqIdx(f.known[0].preset);
            openScreenTitled("Messaging");
            return;
        }
        loratune::Tune tn;
        tn.freqHz = t.freqHz;
        tn.bw = ls::bwCode(t.bwHz);
        tn.sync = f.decoded ? f.sync : (t.nSync ? t.sync[0] : 0x12);
        tn.sf = f.any ? f.sf : 7;
        if (!f.any) {  // nothing heard: the SF of the first network known there, if it has one
            ls::Known k[3];
            const int n = ls::identify(lst::plan(), t.freqHz, t.bwHz, 0, 0, k, 3);
            for (int j = 0; j < n; ++j)
                if (k[j].sf) {
                    tn.sf = k[j].sf;
                    tn.sync = k[j].sync;
                    break;
                }
        }
        loratune::handOff(tn);
        openScreenTitled("Sniffer");
    }

    int detail_ = -1;
    int scroll_ = 0;
    bool canUp_ = false, canDown_ = false;
    uint32_t seen_ = 0;
    uint32_t lastDrawMs_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraScannerScreen;
MANTIS_SCREEN(LoraScannerScreen)

#endif  // MANTIS_HAS_DISPLAY
