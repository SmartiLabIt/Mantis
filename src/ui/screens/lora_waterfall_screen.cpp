// Mantis - screen "Waterfall": the LoRa Waterfall (the loraband tool; the SX1262 is on the C5, driven over the
// link). The radio steps over a region's band reading the RSSI and sends a row a second. At the top, the
// spectrum: the last row as bars and the strongest reading so far as a dot per bin; under it the waterfall,
// a row a second, newest at the top, coloured by how far each reading is over the noise floor (blue, cyan,
// yellow, red). A tap sets a marker on a frequency (its level and how often it was busy show at the top).
// The band button (868, 915, 433) changes the region, Full returns from a zoom; Zoom shows a quarter of the
// width around the marker (or the strongest signal); Rec records the rows to the SD card; Mon opens the
// Monitor on that frequency to find its spreading factor. Receive only (see docs/tools/lora.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "mantis_lora_band.h"
#include "mantis_lora_scan.h"
#include "tools/link/link.h"
#include "tools/loraband/loraband.h"
#include "ui/draw.h"
#include "ui/lora_tune.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/ui.h"  // openScreenTitled - the Monitor on a frequency

namespace mantis::ui {

namespace {

namespace lbt = ::mantis::lorabandtool;
namespace lb = ::mantis::loraband;

constexpr int16_t kBinW = 2;  // pixels per bin: 112 bins across 224 pixels
constexpr int16_t kSpecH = 50;

// The colour of a reading kHeat dB over the floor: dark blue, blue, cyan, yellow, red.
uint16_t heatColor(int h) {
    if (h <= 0) return theme::kBackground;
    if (h <= 10) return theme::rgb(0, 0, static_cast<uint8_t>(70 + h * 18));
    if (h <= 20) return theme::rgb(0, static_cast<uint8_t>((h - 10) * 25), 255);
    if (h <= 30) return theme::rgb(static_cast<uint8_t>((h - 20) * 25), 255, static_cast<uint8_t>(255 - (h - 20) * 25));
    return theme::rgb(255, static_cast<uint8_t>(255 - (h - 30) * 25), 0);
}

const char* planShort(uint8_t plan) {  // four buttons across: the band alone fits
    switch (plan) {
    case lorascan::PlanUs915: return "915";
    case lorascan::PlanEu433: return "433";
    default: return "868";
    }
}

class LoraWaterfallScreen : public Screen {
public:
    const char* title() const override { return "Waterfall"; }
    const char* subtitle() const override { return "Band activity over time"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    uint16_t order() const override { return 148; }

    void enter() override {
        marker_ = -1;
        message_[0] = '\0';
        lbt::start();
    }
    void leave() override { lbt::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (message_[0] && now - messageAt_ > 3000) {
            message_[0] = '\0';
            return true;
        }
        if (lbt::changes() != seen_) {
            seen_ = lbt::changes();
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        const L l = layout(a);
        const lb::Grid& gr = lbt::grid();
        const int fl = lbt::floorDbm();
        char buf[64];

        // The header: the marker (or the region), its level (or the floor); the span (or the recording).
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (marker_ >= 0) snprintf(buf, sizeof(buf), "%.3f MHz", lb::binHz(gr, marker_) / 1e6);
        else snprintf(buf, sizeof(buf), "%s%s", lorascan::planName(lbt::plan()), lbt::zoomed() ? ", zoom" : "");
        g.drawString(buf, l.x, static_cast<int16_t>(a.y + 4));
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(theme::kText);
        const int16_t rx = static_cast<int16_t>(l.x + l.w);
        if (!lbt::radioUp()) {
            g.setTextColor(theme::kWarning);
            strlcpy(buf, c5::available() ? "starting..." : "no C5", sizeof(buf));
        } else if (marker_ >= 0) {
            const int8_t now = lbt::row(0)[marker_], mx = lbt::maxHold()[marker_];
            snprintf(buf, sizeof(buf), "%d/%d dBm", now, mx);  // now / the strongest so far
        } else if (fl != lb::kNone) {
            snprintf(buf, sizeof(buf), "floor %d dBm", fl);
        } else {
            buf[0] = '\0';
        }
        g.drawString(buf, rx, static_cast<int16_t>(a.y + 7));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (message_[0]) {
            g.setTextColor(theme::kAccent);
            strlcpy(buf, message_, sizeof(buf));
        } else if (lbt::recording()) {
            g.setTextColor(theme::kError);
            const char* f = strrchr(lbt::recPath(), '/');
            snprintf(buf, sizeof(buf), "REC %lu  %s", static_cast<unsigned long>(lbt::recRows()), f ? f + 1 : "");
        } else if (marker_ >= 0) {
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "busy in %u of %lu rows", lbt::hits(marker_),
                     static_cast<unsigned long>(lbt::rows()));
        } else {
            g.setTextColor(theme::kTextDim);
            snprintf(buf, sizeof(buf), "%.3f-%.3f, %.1f kHz bins", lbt::span().startHz / 1e6,
                     lbt::span().endHz / 1e6, gr.stepHz / 1000.0);
        }
        draw::fitted(g, buf, l.x, static_cast<int16_t>(a.y + 24), l.w);

        drawSpectrum(g, l, gr, fl);
        drawAxis(g, l);
        drawWaterfall(g, l, gr, fl);
        if (marker_ >= 0) {  // a dotted line through both, so the readings under it still show
            const int16_t mx = static_cast<int16_t>(l.x + marker_ * kBinW + kBinW / 2);
            for (int16_t y = l.specY; y < l.wfY + l.wfH; y = static_cast<int16_t>(y + 3))
                g.drawPixel(mx, y, theme::kText);
        }

        const Btns b = btns(a);
        draw::button(g, b.plan, lbt::zoomed() ? "Full" : planShort(lbt::plan()), true);
        draw::button(g, b.zoom, "Zoom", lbt::canZoomIn());
        draw::button(g, b.rec, lbt::recording() ? "Stop" : "Rec", true);
        draw::button(g, b.mon, "Mon", target() != 0);
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        const L l = layout(a);
        const Btns b = btns(a);
        if (b.plan.contains(tx, ty)) {
            const uint32_t hz = markerHz();
            if (lbt::zoomed()) lbt::zoomOut();
            else lbt::setPlan(static_cast<uint8_t>((lbt::plan() + 1) % lorascan::PlanCount));
            marker_ = hz ? lb::binAt(lbt::grid(), hz) : -1;
            return true;
        }
        if (b.zoom.contains(tx, ty)) {
            const uint32_t hz = target();
            if (lbt::canZoomIn()) {
                lbt::zoomIn(hz ? hz : lbt::span().center());
                marker_ = hz ? lb::binAt(lbt::grid(), hz) : -1;
            }
            return true;
        }
        if (b.rec.contains(tx, ty)) {
            if (lbt::recording()) {
                const char* f = strrchr(lbt::recPath(), '/');
                snprintf(message_, sizeof(message_), "Saved %s", f ? f + 1 : lbt::recPath());
                lbt::stopRec();
            } else if (!lbt::startRec()) {
                strlcpy(message_, "No SD card", sizeof(message_));
            }
            messageAt_ = millis();
            return true;
        }
        if (b.mon.contains(tx, ty)) {
            const uint32_t hz = target();
            if (hz) {
                loratune::Tune t;
                t.freqHz = hz;
                loratune::handOff(t);
                openScreenTitled("Monitor", "LoRa");
            }
            return true;
        }
        if (tx >= l.x && tx < l.x + l.w && ty >= l.specY && ty < l.wfY + l.wfH) {  // a marker on that bin
            const int bin = (tx - l.x) / kBinW;
            marker_ = bin == marker_ ? -1 : bin;
            return true;
        }
        return false;
    }

private:
    struct L {
        int16_t x, w, specY, axisY, wfY, wfH;
    };
    static L layout(const Rect& a) {
        L l;
        l.w = static_cast<int16_t>(lb::kBins * kBinW);
        l.x = static_cast<int16_t>(a.x + (a.w - l.w) / 2);
        l.specY = static_cast<int16_t>(a.y + 42);
        l.axisY = static_cast<int16_t>(l.specY + kSpecH + 2);
        l.wfY = static_cast<int16_t>(l.axisY + 11);
        l.wfH = static_cast<int16_t>(a.y + a.h - 52 - l.wfY);
        return l;
    }
    struct Btns { Rect plan, zoom, rec, mon; };
    static Btns btns(const Rect& a) {
        Btns b;
        const int16_t m = 4, gap = 4, bh = 40;
        const int16_t bw = static_cast<int16_t>((a.w - 2 * m - 3 * gap) / 4);
        const int16_t y = static_cast<int16_t>(a.y + a.h - 6 - bh);
        b.plan = {static_cast<int16_t>(a.x + m), y, bw, bh};
        b.zoom = {static_cast<int16_t>(a.x + m + (bw + gap)), y, bw, bh};
        b.rec = {static_cast<int16_t>(a.x + m + 2 * (bw + gap)), y, bw, bh};
        b.mon = {static_cast<int16_t>(a.x + m + 3 * (bw + gap)), y, bw, bh};
        return b;
    }

    uint32_t markerHz() const { return marker_ >= 0 ? lb::binHz(lbt::grid(), marker_) : 0; }
    // What Zoom and Monitor act on: the marker, else the strongest signal seen; 0 = nothing yet.
    uint32_t target() const {
        if (marker_ >= 0) return markerHz();
        lb::Peak p[1];
        return lbt::peaks(p, 1) ? lb::binHz(lbt::grid(), p[0].bin) : 0;
    }

    // The last row as bars, the max hold as a dot per bin, from 5 dB under the floor to 55 dB over it.
    static void drawSpectrum(Gfx& g, const L& l, const lb::Grid& gr, int fl) {
        g.drawRect(static_cast<int16_t>(l.x - 1), static_cast<int16_t>(l.specY - 1), static_cast<int16_t>(l.w + 2),
                   static_cast<int16_t>(kSpecH + 2), theme::kSeparator);
        if (lbt::rowCount() == 0) return;
        const int lo = fl != lb::kNone ? fl - 5 : -130, span = 60;
        const int8_t* r = lbt::row(0);
        const int8_t* h = lbt::maxHold();
        for (int i = 0; i < gr.n; ++i) {
            const int16_t x = static_cast<int16_t>(l.x + i * kBinW);
            if (r[i] != lb::kNone) {
                int v = (r[i] - lo) * kSpecH / span;
                if (v > kSpecH) v = kSpecH;
                if (v > 0)
                    g.fillRect(x, static_cast<int16_t>(l.specY + kSpecH - v), kBinW, static_cast<int16_t>(v),
                               theme::kAccent);
            }
            if (h[i] != lb::kNone) {
                int v = (h[i] - lo) * kSpecH / span;
                if (v > kSpecH) v = kSpecH;
                if (v > 0) g.fillRect(x, static_cast<int16_t>(l.specY + kSpecH - v), kBinW, 1, theme::kWarning);
            }
        }
    }

    static void drawAxis(Gfx& g, const L& l) {
        const lb::Span& s = lbt::span();
        char buf[16];
        const bool fine = s.width() < 3000000u;
        g.setFont(theme::kFontTiny);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        snprintf(buf, sizeof(buf), fine ? "%.3f" : "%.1f", s.startHz / 1e6);
        g.drawString(buf, l.x, l.axisY);
        g.setTextDatum(lgfx::textdatum_t::top_center);
        snprintf(buf, sizeof(buf), fine ? "%.3f" : "%.1f", s.center() / 1e6);
        g.drawString(buf, static_cast<int16_t>(l.x + l.w / 2), l.axisY);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        snprintf(buf, sizeof(buf), fine ? "%.3f" : "%.1f", s.endHz / 1e6);
        g.drawString(buf, static_cast<int16_t>(l.x + l.w), l.axisY);
        g.setTextDatum(lgfx::textdatum_t::top_left);
    }

    // A row a second, newest at the top; a reading at the floor stays dark.
    static void drawWaterfall(Gfx& g, const L& l, const lb::Grid& gr, int fl) {
        const int rows = lbt::rowCount() < l.wfH ? lbt::rowCount() : l.wfH;
        for (int k = 0; k < rows; ++k) {
            const int8_t* r = lbt::row(k);
            const int16_t y = static_cast<int16_t>(l.wfY + k);
            for (int i = 0; i < gr.n; ++i) {
                const int h = lb::heat(r[i], fl);
                if (h > 0) g.drawFastHLine(static_cast<int16_t>(l.x + i * kBinW), y, kBinW, heatColor(h));
            }
        }
        if (rows == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "Sweeping the band: a row a second, newest at the top.", l.x,
                          static_cast<int16_t>(l.wfY + 4), l.w, 16);
        }
    }

    int marker_ = -1;
    uint32_t seen_ = 0;
    uint32_t messageAt_ = 0;
    char message_[48] = "";
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraWaterfallScreen;
MANTIS_SCREEN(LoraWaterfallScreen)

#endif  // MANTIS_HAS_DISPLAY
