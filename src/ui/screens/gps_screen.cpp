// Mantis - screen "GPS": position, satellites and UTC time from the NEO-6M.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cmath>
#include <cstdio>

#include "hal/hal.h"
#include "tools/gps/gps.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

// Decimal degrees -> "dd.dddddd H" (H = hemisphere), without relying on %f formatting.
void coordStr(double v, char pos, char neg, char* buf, size_t n) {
    const char h = (v < 0) ? neg : pos;
    const double a = (v < 0) ? -v : v;
    long deg = static_cast<long>(a);
    long frac = static_cast<long>((a - static_cast<double>(deg)) * 1000000.0 + 0.5);
    if (frac >= 1000000) {
        frac -= 1000000;
        ++deg;
    }
    snprintf(buf, n, "%ld.%06ld %c", deg, frac, h);
}

class GpsScreen : public Screen {
public:
    const char* title() const override { return "GPS"; }
    const char* subtitle() const override { return "Position and UTC time (NEO-6M)"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return ""; }  // flat list with the other modules
    const char* icon() const override { return "locate"; }
    uint32_t requiredCaps() const override { return hal::CapGps; }
    uint16_t order() const override { return 100; }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 500) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        const nmea::Fix& f = gps::fix();
        const int16_t x = static_cast<int16_t>(a.x + 12);
        int16_t y = static_cast<int16_t>(a.y + 10);

        const char* status;
        uint16_t scol;
        if (!gps::receiving()) {
            status = "No data from module";
            scol = theme::kError;
        } else if (f.valid) {
            status = (f.quality >= 2) ? "Fix - DGPS" : "Fix";
            scol = theme::kAccent;
        } else {
            status = "Searching...";
            scol = theme::kWarning;
        }
        g.setFont(theme::kFontBold);
        g.setTextColor(scol);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(status, x, y);
        y = static_cast<int16_t>(y + 24);

        g.setFont(theme::kFontSmall);
        char v[32];

        auto row = [&](const char* label, const char* value) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(label, x, y);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(value, static_cast<int16_t>(a.x + a.w - 12), y);
            g.drawFastHLine(x, static_cast<int16_t>(y + 18), static_cast<int16_t>(a.w - 24), theme::kSeparator);
            y = static_cast<int16_t>(y + 21);  // tight enough that all 10 fix rows clear the button
        };

        snprintf(v, sizeof(v), "%u", static_cast<unsigned>(f.inView));
        row("In view", v);
        if (f.inView > 0) {
            snprintf(v, sizeof(v), "%u dB", static_cast<unsigned>(f.bestSnr));
            row("Best signal", v);
        }
        snprintf(v, sizeof(v), "%u", static_cast<unsigned>(f.satellites));
        row("Used in fix", v);

        if (f.valid) {
            coordStr(f.lat, 'N', 'S', v, sizeof(v));
            row("Latitude", v);
            coordStr(f.lon, 'E', 'W', v, sizeof(v));
            row("Longitude", v);
            snprintf(v, sizeof(v), "%d m", static_cast<int>(lroundf(f.altitude)));
            row("Altitude", v);
            snprintf(v, sizeof(v), "%d km/h", static_cast<int>(lroundf(f.speedKnots * 1.852f)));
            row("Speed", v);
            const int t = static_cast<int>(lroundf(f.hdop * 10.0f));
            snprintf(v, sizeof(v), "%d.%d", t / 10, t % 10);
            row("HDOP", v);
        } else {
            row("Latitude", "--");
            row("Longitude", "--");
        }

        if (f.hasTime) {
            snprintf(v, sizeof(v), "%02u:%02u:%02u", static_cast<unsigned>(f.hour),
                     static_cast<unsigned>(f.minute), static_cast<unsigned>(f.second));
            row("UTC time", v);
        }
        if (f.hasDate) {
            snprintf(v, sizeof(v), "%02u/%02u/%04u", static_cast<unsigned>(f.day),
                     static_cast<unsigned>(f.month), static_cast<unsigned>(f.year));
            row("UTC date", v);
        }

        if (f.valid) {
            const Rect btn = clockButton(a);
            if (msgAt_ != 0 && millis() - msgAt_ < 3000) {
                g.setFont(theme::kFontSmall);
                g.setTextColor(theme::kAccent);
                g.setTextDatum(lgfx::textdatum_t::middle_center);
                g.drawString("Clock set from GPS", static_cast<int16_t>(btn.x + btn.w / 2),
                             static_cast<int16_t>(btn.y + btn.h / 2));
            } else {
                draw::button(g, btn, "Set clock from GPS");
            }
        } else if (gps::receiving()) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::fitted(g, "A fix needs a clear view of the sky.", x,
                         static_cast<int16_t>(a.y + a.h - 22), static_cast<int16_t>(a.w - 24));
        }
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        if (!gps::fix().valid) return false;
        if (clockButton(a).contains(tx, ty)) {
            if (gps::syncClock()) msgAt_ = millis();
            return true;
        }
        return false;
    }

private:
    Rect clockButton(const Rect& a) const {
        return {static_cast<int16_t>(a.x + 12), static_cast<int16_t>(a.y + a.h - 40),
                static_cast<int16_t>(a.w - 24), 32};
    }

    uint32_t lastDraw_ = 0;
    uint32_t msgAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::GpsScreen;
MANTIS_SCREEN(GpsScreen)

#endif  // MANTIS_HAS_DISPLAY
