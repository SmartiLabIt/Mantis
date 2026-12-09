// Mantis - screen "Wardrive": log Wi-Fi access points with the GPS position to a WiGLE CSV.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/gps/gps.h"
#include "tools/wardrive/wardrive.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

// Compact signed degrees with four decimals, without %f: "41.9619".
void coord4(char* b, size_t n, double v) {
    const char* sign = (v < 0) ? "-" : "";
    const double a = (v < 0) ? -v : v;
    long deg = static_cast<long>(a);
    long frac = static_cast<long>((a - static_cast<double>(deg)) * 10000.0 + 0.5);
    if (frac >= 10000) {
        frac -= 10000;
        ++deg;
    }
    snprintf(b, n, "%s%ld.%04ld", sign, deg, frac);
}

class WardriveScreen : public Screen {
public:
    const char* title() const override { return "Wardrive"; }
    const char* subtitle() const override { return "Log APs with GPS position (WiGLE CSV)"; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "sd"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24 | hal::CapGps | hal::CapSdCard; }
    uint16_t order() const override { return 185; }

    void enter() override { wardrive::start(); }
    void leave() override { wardrive::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 500) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        int16_t y = static_cast<int16_t>(a.y + 10);
        const nmea::Fix& f = gps::fix();

        const char* status;
        uint16_t scol;
        if (!wardrive::fileOpen()) {
            status = "No SD card";
            scol = theme::kError;
        } else if (f.valid && wardrive::inExclusion()) {
            status = "Exclusion zone (paused)";
            scol = theme::kCyan;
        } else if (f.valid) {
            status = "Logging";
            scol = theme::kAccent;
        } else {
            status = "Waiting for GPS fix";
            scol = theme::kWarning;
        }
        g.setFont(theme::kFontBold);
        g.setTextColor(scol);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(status, x, y);
        y = static_cast<int16_t>(y + 28);

        g.setFont(theme::kFontSmall);
        char v[40];
        auto row = [&](const char* label, const char* value) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(label, x, y);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(value, static_cast<int16_t>(a.x + a.w - 12), y);
            g.drawFastHLine(x, static_cast<int16_t>(y + 18), static_cast<int16_t>(a.w - 24),
                            theme::kSeparator);
            y = static_cast<int16_t>(y + 24);
        };

        snprintf(v, sizeof(v), "%d", wardrive::logged());
        row("APs logged", v);

        if (f.valid) snprintf(v, sizeof(v), "fix, %u sat", static_cast<unsigned>(f.satellites));
        else snprintf(v, sizeof(v), "%u in view", static_cast<unsigned>(f.inView));
        row("GPS", v);

        if (f.valid) {
            char la[16], lo[16];
            coord4(la, sizeof(la), f.lat);
            coord4(lo, sizeof(lo), f.lon);
            snprintf(v, sizeof(v), "%s, %s", la, lo);
        } else {
            snprintf(v, sizeof(v), "--");
        }
        row("Position", v);

        const char* p = wardrive::path();
        const char* base = p;
        for (const char* c = p; *c; ++c)
            if (*c == '/') base = c + 1;
        // The file name is long: give it the whole width, fitted. A right-aligned value here would
        // slide left under the "File" label and overlap it.
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("File", x, y);
        g.setTextColor(theme::kText);
        const int16_t fx = static_cast<int16_t>(x + 44);
        draw::fitted(g, base[0] ? base : "--", fx, y, static_cast<int16_t>(a.x + a.w - 12 - fx));
        g.drawFastHLine(x, static_cast<int16_t>(y + 18), static_cast<int16_t>(a.w - 24), theme::kSeparator);
        y = static_cast<int16_t>(y + 24);

        char zc[24];
        snprintf(zc, sizeof(zc), "%d active", wardrive::zoneCount());
        row("Exclusion zones", zc);

        // Field actions, all on-screen (this is an autonomous device - no console): mark a POI, add or
        // clear an exclusion zone at the current position.
        draw::button(g, poiButton(a), "POI", f.valid);
        draw::button(g, zoneButton(a), "Zone", f.valid);
        draw::button(g, clearButton(a), "Clear", wardrive::zoneCount() > 0);

        const bool showMsg = msgAt_ != 0 && millis() - msgAt_ < 2500;
        g.setTextColor(showMsg ? theme::kAccent : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, showMsg ? msg_ : "Leave this screen to stop and save.", x,
                     static_cast<int16_t>(a.y + a.h - 20), static_cast<int16_t>(a.w - 24));
    }

    bool tap(int16_t tx, int16_t ty, const Rect& a) override {
        const nmea::Fix& f = gps::fix();
        if (poiButton(a).contains(tx, ty)) {
            if (!f.valid) msg_ = "POI needs a fix";
            else msg_ = wardrive::markPoi("") ? "POI saved" : "POI not saved";
            msgAt_ = millis();
            return true;
        }
        if (zoneButton(a).contains(tx, ty)) {
            if (!f.valid) msg_ = "Zone needs a fix";
            else msg_ = wardrive::addZone(f.lat, f.lon, 100.0f) ? "Zone added (100 m)" : "Zone list full";
            msgAt_ = millis();
            return true;
        }
        if (clearButton(a).contains(tx, ty)) {
            wardrive::clearZones();
            msg_ = "Zones cleared";
            msgAt_ = millis();
            return true;
        }
        return false;
    }

private:
    Rect poiButton(const Rect& a) const {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + a.h - 74),
                static_cast<int16_t>(a.w / 3 - 10), 36};
    }
    Rect zoneButton(const Rect& a) const {
        return {static_cast<int16_t>(a.x + a.w / 3 + 2), static_cast<int16_t>(a.y + a.h - 74),
                static_cast<int16_t>(a.w / 3 - 10), 36};
    }
    Rect clearButton(const Rect& a) const {
        return {static_cast<int16_t>(a.x + 2 * a.w / 3 + 2), static_cast<int16_t>(a.y + a.h - 74),
                static_cast<int16_t>(a.w / 3 - 10), 36};
    }

    uint32_t lastDraw_ = 0;
    uint32_t msgAt_ = 0;
    const char* msg_ = "";
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::WardriveScreen;
MANTIS_SCREEN(WardriveScreen)

#endif  // MANTIS_HAS_DISPLAY
