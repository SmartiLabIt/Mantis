// Mantis - the "Exclusion zones" panel. See zones_panel.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/zones_panel.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "tools/gps/gps.h"
#include "tools/gps/zones.h"
#include "ui/draw.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMsgMs = 3000;
constexpr int16_t kRowsY = 72;   // first zone row, from the top of the area
constexpr int16_t kRowH = 24;    // tall enough to tap one zone on a resistive panel

// A fix the zones can use: the module is talking and has a position.
bool fixed() { return gps::begun() && gps::receiving() && gps::fix().valid; }

// "35 m away", "1.2 km away".
void awayText(double m, char* out, size_t n) {
    if (m < 1000.0) snprintf(out, n, "%d m away", static_cast<int>(m + 0.5));
    else snprintf(out, n, "%.1f km away", m / 1000.0);
}

Rect rowRect(const Rect& a, int i) {
    return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + kRowsY + kRowH * i),
            static_cast<int16_t>(a.w - 16), kRowH};
}

}  // namespace

void ZonesPanel::open() {
    open_ = true;
    typing_ = false;
    msg_[0] = '\0';
    msgAt_ = 0;
    clearArmedAt_ = 0;
    selected_ = -1;
}

void ZonesPanel::say(const char* text) {
    strlcpy(msg_, text, sizeof(msg_));
    msgAt_ = millis();
}

ZonesPanel::Btns ZonesPanel::btns(const Rect& a) {
    const int16_t m = 8, gap = 6, bh = 34;
    const int16_t half = static_cast<int16_t>((a.w - 2 * m - gap) / 2);
    const int16_t y2 = static_cast<int16_t>(a.y + a.h - 6 - bh);
    const int16_t y1 = static_cast<int16_t>(y2 - gap - bh);
    const int16_t x1 = static_cast<int16_t>(a.x + m), x2 = static_cast<int16_t>(a.x + m + half + gap);
    Btns b;
    b.add = {x1, y1, half, bh};
    b.remove = {x2, y1, half, bh};
    b.rename = {x1, y2, half, bh};
    b.clear = {x2, y2, half, bh};
    return b;
}

// The zone Delete and Rename act on: the one picked in the list, else the one you are in (with a fix).
int ZonesPanel::target() const {
    if (selected_ >= 0 && selected_ < zones::count()) return selected_;
    if (!fixed()) return -1;
    const nmea::Fix& f = gps::fix();
    return zones::inside(f.lat, f.lon);
}

void ZonesPanel::draw(Gfx& g, const Rect& a) {
    if (typing_) {
        kb_.draw(g, a);
        return;
    }
    const int16_t x = static_cast<int16_t>(a.x + 12);
    const int16_t bw = static_cast<int16_t>(a.w - 24);
    const int16_t rx = static_cast<int16_t>(a.x + a.w - 12);
    const uint32_t now = millis();
    const bool fix = fixed();
    const nmea::Fix& f = gps::fix();
    const int n = zones::count();
    if (selected_ >= n) selected_ = -1;  // deleted meanwhile (the console)
    const int here = fix ? zones::inside(f.lat, f.lon) : -1;
    const int tgt = target();
    if (clearArmedAt_ != 0 && now - clearArmedAt_ > kMsgMs) clearArmedAt_ = 0;
    char buf[48], nm[zones::kNameMax + 1];

    // Header, where you are, and what a zone does.
    g.setFont(theme::kFontSmall);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.setTextColor(theme::kTextDim);
    g.drawString("EXCLUSION ZONES", x, static_cast<int16_t>(a.y + 6));
    g.setTextDatum(lgfx::textdatum_t::top_right);
    snprintf(buf, sizeof(buf), "%d of %d", n, zones::kMax);
    g.drawString(buf, rx, static_cast<int16_t>(a.y + 6));
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.setFont(theme::kFontBold);
    if (!fix) {
        g.setTextColor(theme::kWarning);
        strlcpy(buf, "No GPS fix", sizeof(buf));
    } else if (here >= 0) {
        g.setTextColor(theme::kWarning);
        zones::name(here, nm, sizeof(nm));
        snprintf(buf, sizeof(buf), "Inside: %s", nm);
    } else {
        g.setTextColor(theme::kAccent);
        strlcpy(buf, "Outside the zones", sizeof(buf));
    }
    draw::fitted(g, buf, x, static_cast<int16_t>(a.y + 26), bw);
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kTextDim);
    draw::fitted(g, "Inside a zone: no position", x, static_cast<int16_t>(a.y + 48), bw);
    g.drawFastHLine(x, static_cast<int16_t>(a.y + kRowsY - 4), bw, theme::kSeparator);

    // The zones, each a row to tap to pick it: name, radius and how far its centre is (never the
    // coordinates, which would show on a screenshot where home is).
    if (n == 0) {
        g.setTextColor(theme::kTextDim);
        g.drawString("None set.", x, static_cast<int16_t>(a.y + kRowsY + 4));
    }
    for (int i = 0; i < n; ++i) {
        double la = 0, lo = 0;
        float r = 0;
        zones::at(i, la, lo, r);
        const Rect rr = rowRect(a, i);
        if (i == selected_) g.fillRoundRect(rr.x, rr.y, rr.w, rr.h, 4, theme::kPanelSel);
        draw::addControl(rr);  // the joystick can pick a zone too
        const int16_t ty = static_cast<int16_t>(rr.y + 4);
        g.setTextColor(i == here ? theme::kWarning : theme::kText);
        int16_t rightW = 0;
        if (fix) {  // the distance on the right, the name and radius fitted in what is left
            if (i == here) strlcpy(buf, "you are here", sizeof(buf));
            else awayText(zones::distanceTo(i, f.lat, f.lon), buf, sizeof(buf));
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(buf, rx, ty);
            rightW = static_cast<int16_t>(g.textWidth(buf) + 8);
        }
        zones::name(i, nm, sizeof(nm));
        snprintf(buf, sizeof(buf), "%s  %d m", nm, static_cast<int>(r + 0.5f));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, buf, x, ty, static_cast<int16_t>(bw - rightW));
    }

    // A message for a moment after a button, else what the buttons act on now.
    const int16_t my = static_cast<int16_t>(a.y + kRowsY + kRowH * zones::kMax + 4);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    if (msgAt_ != 0 && now - msgAt_ < kMsgMs) {
        g.setTextColor(theme::kAccent);
        strlcpy(buf, msg_, sizeof(buf));
    } else if (tgt >= 0) {
        g.setTextColor(theme::kTextDim);
        zones::name(tgt, nm, sizeof(nm));
        snprintf(buf, sizeof(buf), "Selected: %s", nm);
    } else if (n > 0) {
        g.setTextColor(theme::kTextDim);
        strlcpy(buf, "Tap a zone to select it", sizeof(buf));
    } else if (!fix) {
        g.setTextColor(theme::kWarning);
        strlcpy(buf, "Adding a zone needs a fix", sizeof(buf));
    } else {
        g.setTextColor(theme::kTextDim);
        snprintf(buf, sizeof(buf), "Add here: %d m around you", static_cast<int>(zones::kDefaultRadius));
    }
    draw::fitted(g, buf, x, my, bw);

    // Adding needs a fix (a zone is centred where you are); renaming and deleting do not.
    const Btns b = btns(a);
    draw::button(g, b.add, "Add here", fix && n < zones::kMax);
    draw::button(g, b.remove, "Delete", tgt >= 0);
    draw::button(g, b.rename, "Rename", tgt >= 0);
    draw::button(g, b.clear, clearArmedAt_ != 0 ? "Tap again" : "Delete all", n > 0);
}

void ZonesPanel::finishTyping(Keyboard::Result r) {
    typing_ = false;
    char text[48], nm[zones::kNameMax + 1];
    if (r != Keyboard::Result::Done) {
        say(typingFor_ < 0 ? "Not added" : "Name not changed");
        return;
    }
    if (typingFor_ < 0) {  // a new zone, where Add here was tapped
        if (!zones::add(newLat_, newLon_, zones::kDefaultRadius, kb_.text())) {
            snprintf(text, sizeof(text), "The list is full (%d zones)", zones::kMax);
        } else {
            zones::name(zones::count() - 1, nm, sizeof(nm));
            snprintf(text, sizeof(text), "%s added, %d m", nm, static_cast<int>(zones::kDefaultRadius));
        }
    } else {
        zones::rename(typingFor_, kb_.text());
        zones::name(typingFor_, nm, sizeof(nm));
        snprintf(text, sizeof(text), "Renamed: %s", nm);
    }
    say(text);
}

bool ZonesPanel::tap(int16_t tx, int16_t ty, const Rect& a) {
    if (typing_) {
        const Keyboard::Result r = kb_.tap(tx, ty, a);
        if (r == Keyboard::Result::None) return false;
        if (r != Keyboard::Result::Changed) finishTyping(r);
        return true;
    }
    char text[48], nm[zones::kNameMax + 1];
    for (int i = 0; i < zones::count(); ++i) {
        if (rowRect(a, i).contains(tx, ty)) {  // select a zone, or let go of it
            selected_ = (selected_ == i) ? -1 : i;
            return true;
        }
    }
    const Btns b = btns(a);
    if (b.add.contains(tx, ty)) {
        if (!fixed()) {
            say("No GPS fix: adding needs one");
        } else if (zones::count() >= zones::kMax) {
            snprintf(text, sizeof(text), "The list is full (%d zones)", zones::kMax);
            say(text);
        } else {
            newLat_ = gps::fix().lat;  // here, now: the fix may drop while the name is typed
            newLon_ = gps::fix().lon;
            typingFor_ = -1;
            kb_.open("Name this zone (e.g. Home)", "", zones::kNameMax);
            typing_ = true;
        }
        return true;
    }
    if (b.remove.contains(tx, ty) || b.rename.contains(tx, ty)) {
        const int t = target();
        if (t < 0) {
            say("Tap a zone first");
        } else if (b.rename.contains(tx, ty)) {
            typingFor_ = t;
            kb_.open("New name for this zone", zones::label(t), zones::kNameMax);
            typing_ = true;
        } else {
            zones::name(t, nm, sizeof(nm));
            zones::remove(t);
            selected_ = -1;
            snprintf(text, sizeof(text), "%s deleted", nm);
            say(text);
        }
        return true;
    }
    if (b.clear.contains(tx, ty)) {
        if (zones::count() == 0) {
            say("No zones to delete");
        } else if (clearArmedAt_ != 0 && millis() - clearArmedAt_ <= kMsgMs) {
            zones::clear();
            clearArmedAt_ = 0;
            selected_ = -1;
            say("All zones deleted");
        } else {
            clearArmedAt_ = millis();
            say("Tap again to delete all zones");
        }
        return true;
    }
    return false;
}

bool ZonesPanel::back() {
    if (!open_) return false;
    if (typing_) finishTyping(Keyboard::Result::Cancel);
    else close();
    return true;
}

bool ZonesPanel::buttons(uint8_t fired) {
    if (!open_) return false;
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
    if (fired & hal::BtnBack) {
        close();
        return true;
    }
    return false;  // Up/Down/OK move over the rows and buttons (the UI's focus ring)
}

}  // namespace mantis::ui

#endif  // MANTIS_HAS_DISPLAY
