// Mantis - screen "Clock": date, time and time zone, and setting them with the stylus.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "core/clock.h"
#include "drivers/rtc.h"
#include "hal/hal.h"
#include "mantis_version.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

enum class Mode { View, Edit, Zone };

// The fields of the date and time being set.
enum Field { Year, Month, Day, Hour, Minute, kFields };
const char* const kFieldNames[kFields] = {"Year", "Month", "Day", "Hour", "Minute"};

int daysInMonth(int year, int month) {
    static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : kDays[month - 1];
}

class ClockScreen : public Screen {
public:
    const char* title() const override { return "Clock"; }
    const char* subtitle() const override {
        return clock::valid() ? "Date, time and time zone" : "Time not set: tap to set it";
    }
    const char* icon() const override { return "clock"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Clock"; }  // its own entry under Modules
    uint16_t order() const override { return 190; }

    void enter() override { mode_ = Mode::View; }
    void leave() override { mode_ = Mode::View; }

    bool update() override {
        if (mode_ != Mode::View) return false;
        const uint32_t now = millis();
        if (now - last_ < 1000) return false;  // the seconds
        last_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        switch (mode_) {
            case Mode::View: drawView(g, area); break;
            case Mode::Edit: drawEdit(g, area); break;
            case Mode::Zone: drawZone(g, area); break;
        }
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        switch (mode_) {
            case Mode::View: return tapView(x, y, area);
            case Mode::Edit: return tapEdit(x, y, area);
            case Mode::Zone: return tapZone(x, y, area);
        }
        return false;
    }

private:
    // ---- view ---------------------------------------------------------------------------------

    Rect setButton(const Rect& a) const { return {12, static_cast<int16_t>(a.y + a.h - 100), static_cast<int16_t>(a.w - 24), 40}; }
    Rect zoneButton(const Rect& a) const { return {12, static_cast<int16_t>(a.y + a.h - 52), static_cast<int16_t>(a.w - 24), 40}; }

    void drawView(Gfx& g, const Rect& a) {
        const int16_t cx = a.x + a.w / 2;
        char text[48];
        struct tm t;
        const bool known = clock::local(t);
        g.setTextDatum(lgfx::textdatum_t::top_center);
        g.setFont(theme::kFontTitle);
        g.setTextColor(known ? theme::kAccent : theme::kTextDim);
        if (known) strftime(text, sizeof(text), "%H:%M:%S", &t);
        else snprintf(text, sizeof(text), "--:--:--");
        g.drawString(text, cx, a.y + 14);
        g.setFont(theme::kFontText);
        g.setTextColor(known ? theme::kText : theme::kTextDim);
        if (known) {
            char weekday[12], month[12];
            strftime(weekday, sizeof(weekday), "%A", &t);
            strftime(month, sizeof(month), "%B", &t);
            snprintf(text, sizeof(text), "%s %d %s %d", weekday, t.tm_mday, month, t.tm_year + 1900);
        } else {
            snprintf(text, sizeof(text), "Time not set");
        }
        // Long locales (full weekday + month) overflow the width and clip the year: shrink to fit.
        if (g.textWidth(text) > a.w - 8) g.setFont(theme::kFontSmall);
        g.drawString(text, cx, a.y + 56);

        int16_t y = a.y + 92;
        const int preset = clock::currentZonePreset();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        g.drawString("Zone", 12, y);
        g.setTextColor(theme::kText);
        draw::fitted(g, preset >= 0 ? clock::zonePreset(preset).name : clock::zone(), 90, y, a.w - 102);
        y += 21;
        draw::keyValue(g, 12, y, "Source", clock::sourceName(clock::source()));
        y += 21;
        if (hal::has(hal::CapRtc)) {
            float c = 0;
            if (rtc::temperature(c)) snprintf(text, sizeof(text), "DS3231, %.1f C", c);
            else snprintf(text, sizeof(text), "DS3231, not answering");
        } else {
            snprintf(text, sizeof(text), "none: lost at restart");
        }
        draw::keyValue(g, 12, y, "Clock", text);

        draw::button(g, setButton(a), "Set date and time");
        draw::button(g, zoneButton(a), "Time zone");
    }

    bool tapView(int16_t x, int16_t y, const Rect& a) {
        if (setButton(a).contains(x, y)) {
            startEdit();
            return true;
        }
        if (zoneButton(a).contains(x, y)) {
            mode_ = Mode::Zone;
            list_.reset();
            const int current = clock::currentZonePreset();
            list_.place(a);
            if (current >= 0) {  // open on the page of the current zone
                while (current >= list_.first() + list_.rows() && list_.page(+1, clock::zonePresetCount())) {}
            }
            return true;
        }
        return false;
    }

    // ---- setting date and time ----------------------------------------------------------------

    void startEdit() {
        struct tm t;
        if (clock::local(t)) {
            v_[Year] = t.tm_year + 1900;
            v_[Month] = t.tm_mon + 1;
            v_[Day] = t.tm_mday;
            v_[Hour] = t.tm_hour;
            v_[Minute] = t.tm_min;
        } else {  // start from the day the firmware was built
            int y = 2026, m = 1, d = 1;
            sscanf(MANTIS_BUILD_DATE, "%d-%d-%d", &y, &m, &d);
            v_[Year] = y;
            v_[Month] = m;
            v_[Day] = d;
            v_[Hour] = 12;
            v_[Minute] = 0;
        }
        mode_ = Mode::Edit;
    }

    Rect rowRect(const Rect& a, int field) const {
        return {0, static_cast<int16_t>(a.y + 8 + field * 42), a.w, 40};
    }
    Rect minusButton(const Rect& a, int field) const {
        const Rect r = rowRect(a, field);
        return {96, static_cast<int16_t>(r.y + 3), 40, 34};
    }
    Rect plusButton(const Rect& a, int field) const {
        const Rect r = rowRect(a, field);
        return {static_cast<int16_t>(a.w - 52), static_cast<int16_t>(r.y + 3), 40, 34};
    }
    Rect cancelButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 48), static_cast<int16_t>(a.w / 2 - 18), 40};
    }
    Rect saveButton(const Rect& a) const {
        return {static_cast<int16_t>(a.w / 2 + 6), static_cast<int16_t>(a.y + a.h - 48),
                static_cast<int16_t>(a.w / 2 - 18), 40};
    }

    void drawEdit(Gfx& g, const Rect& a) {
        char text[8];
        for (int f = 0; f < kFields; ++f) {
            const Rect r = rowRect(a, f);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            g.drawString(kFieldNames[f], 12, r.y + r.h / 2);
            draw::button(g, minusButton(a, f), "-");
            draw::button(g, plusButton(a, f), "+");
            snprintf(text, sizeof(text), f == Year ? "%04d" : "%02d", v_[f]);
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            const Rect m = minusButton(a, f);
            const Rect p = plusButton(a, f);
            g.drawString(text, (m.x + m.w + p.x) / 2, r.y + r.h / 2 + 1);
        }
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_center);
        g.drawString("Local time, seconds set to 00", a.w / 2, rowRect(a, kFields).y + 2);
        draw::button(g, cancelButton(a), "Cancel");
        draw::button(g, saveButton(a), "Save");
    }

    void step(int field, int delta) {
        static const int kMin[kFields] = {2025, 1, 1, 0, 0};
        static const int kMax[kFields] = {2099, 12, 31, 23, 59};
        const int lo = kMin[field];
        const int hi = field == Day ? daysInMonth(v_[Year], v_[Month]) : kMax[field];
        int v = v_[field] + delta;
        if (v > hi) v = lo;  // wraps around, like a watch
        if (v < lo) v = hi;
        v_[field] = v;
        const int dim = daysInMonth(v_[Year], v_[Month]);
        if (v_[Day] > dim) v_[Day] = dim;
    }

    bool tapEdit(int16_t x, int16_t y, const Rect& a) {
        for (int f = 0; f < kFields; ++f) {
            if (minusButton(a, f).contains(x, y)) {
                step(f, -1);
                return true;
            }
            if (plusButton(a, f).contains(x, y)) {
                step(f, +1);
                return true;
            }
        }
        if (cancelButton(a).contains(x, y)) {
            mode_ = Mode::View;
            return true;
        }
        if (saveButton(a).contains(x, y)) {
            clock::setLocal(v_[Year], v_[Month], v_[Day], v_[Hour], v_[Minute], 0);
            mode_ = Mode::View;
            return true;
        }
        return false;
    }

    // ---- time zone ----------------------------------------------------------------------------

    void drawZone(Gfx& g, const Rect& a) {
        list_.place(a);
        const int n = clock::zonePresetCount();
        const int current = clock::currentZonePreset();
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kText);
        g.drawString(current >= 0 ? "Tap your time zone" : "Custom zone set from the console", h.x + 8,
                     h.y + h.h / 2);
        for (int v = 0; v < list_.rows() && list_.first() + v < n; ++v) {
            const int i = list_.first() + v;
            const Rect r = list_.row(v);
            const clock::ZonePreset& z = clock::zonePreset(i);
            const bool chosen = i == current;
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setFont(theme::kFontBold);
            g.setTextColor(chosen ? theme::kAccent : theme::kText);
            draw::fitted(g, z.name, r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 16));
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::fitted(g, z.places, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 16));
            g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
        }
        list_.drawFrame(g, n);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, n));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, n));
        draw::button(g, list_.button(2, 3), "Back");
    }

    bool tapZone(int16_t x, int16_t y, const Rect& a) {
        list_.place(a);
        const int n = clock::zonePresetCount();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, n);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, n);
        if (list_.button(2, 3).contains(x, y)) {
            mode_ = Mode::View;
            return true;
        }
        const int i = list_.hit(x, y, n);
        if (i < 0) return false;
        clock::setZone(clock::zonePreset(i).posix);
        mode_ = Mode::View;
        return true;
    }

    Mode mode_ = Mode::View;
    uint32_t last_ = 0;
    int v_[kFields] = {2026, 1, 1, 12, 0};
    ListLayout list_;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::ClockScreen;
MANTIS_SCREEN(ClockScreen)

#endif  // MANTIS_HAS_DISPLAY
