// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/draw.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "ui/theme.h"

namespace mantis::ui::draw {

// ---- focus/navigation registry ------------------------------------------------------------------
// button() and arrowButton() add each ENABLED control they draw to this per-frame list, so the UI can
// move a joystick focus ring over them and activate the focused one (ui.cpp). The screen render clears
// it (beginControls) just before drawing the screen, so it holds exactly that screen's live controls.
namespace {
constexpr uint8_t kMaxControls = 24;
Rect g_controls[kMaxControls];
uint8_t g_controlN = 0;
const char* g_footerHint = nullptr;
void registerControl(const Rect& r) {
    if (g_controlN < kMaxControls) g_controls[g_controlN++] = r;
}
}  // namespace

void beginControls() {
    g_controlN = 0;
    g_footerHint = nullptr;
}
void setFooterHint(const char* text) { g_footerHint = text; }
const char* footerHint() { return g_footerHint; }
uint8_t controlCount() { return g_controlN; }
Rect controlAt(uint8_t i) { return i < g_controlN ? g_controls[i] : Rect{0, 0, 0, 0}; }
void addControl(const Rect& r) { registerControl(r); }

void alphaMap(Gfx& g, int16_t x, int16_t y, uint16_t w, uint16_t h, const uint8_t* data,
              uint32_t fg24, uint32_t bg24) {
    uint16_t palette[16];
    for (int a = 0; a < 16; ++a) {
        auto mix = [a](uint32_t f, uint32_t b, int shift) {
            const int fc = (f >> shift) & 0xFF;
            const int bc = (b >> shift) & 0xFF;
            return static_cast<uint8_t>(bc + (fc - bc) * a / 15);
        };
        palette[a] = g.color565(mix(fg24, bg24, 16), mix(fg24, bg24, 8), mix(fg24, bg24, 0));
    }
    const uint16_t rowBytes = (w + 1) / 2;
    g.startWrite();
    for (uint16_t row = 0; row < h; ++row) {
        const uint8_t* src = data + row * rowBytes;
        for (uint16_t col = 0; col < w; ++col) {
            const uint8_t a = (col & 1) ? (src[col / 2] & 0x0F) : (src[col / 2] >> 4);
            if (a != 0) g.drawPixel(x + col, y + row, palette[a]);
        }
    }
    g.endWrite();
}

void alphaMapCentered(Gfx& g, int16_t cx, int16_t y, uint16_t w, uint16_t h, const uint8_t* data,
                      uint32_t fg24, uint32_t bg24) {
    alphaMap(g, static_cast<int16_t>(cx - w / 2), y, w, h, data, fg24, bg24);
}

void keyValue(Gfx& g, int16_t x, int16_t y, const char* key, const char* value) {
    // One format on every screen (settings style): a dim label on the left, a bright value aligned
    // to the right edge. The value is cut with "..." if it would reach the label. `y` is the row top.
    const int16_t mid = static_cast<int16_t>(y + 8);
    const int16_t right = static_cast<int16_t>(g.width() - 12);
    g.setFont(theme::kFontSmall);
    g.setTextDatum(lgfx::textdatum_t::middle_left);
    g.setTextColor(theme::kTextDim);
    g.drawString(key, x, mid);
    const int16_t labelEnd = static_cast<int16_t>(x + g.textWidth(key) + 8);

    char buf[48];
    strncpy(buf, value, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    size_t len = strlen(buf);
    while (len > 1 && right - g.textWidth(buf) < labelEnd) {
        buf[--len] = '\0';
        if (len > 3) memcpy(buf + len - 3, "...", 3);
    }
    g.setTextDatum(lgfx::textdatum_t::middle_right);
    g.setTextColor(theme::kText);
    g.drawString(buf, right, mid);
}

void button(Gfx& g, const Rect& r, const char* label, bool enabled) {
    if (enabled) registerControl(r);  // focusable by the joystick
    const uint16_t c = enabled ? theme::kAccent : theme::kTextFaint;
    g.drawRoundRect(r.x, r.y, r.w, r.h, 5, c);
    g.setTextColor(c);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    // Keep the label inside the button: use the bold font if it fits, else a smaller one, then
    // truncate as a last resort so it never spills over the border.
    g.setFont(theme::kFontBold);  // every button label stays bold, for one look
    char buf[24];
    strncpy(buf, label, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    size_t len = strlen(buf);
    while (len > 1 && g.textWidth(buf) > r.w - 4) buf[--len] = '\0';  // only cut if truly too wide
    g.drawString(buf, r.x + r.w / 2, r.y + r.h / 2 + 1);
}

void arrowButton(Gfx& g, const Rect& r, Arrow arrow, bool enabled) {
    if (enabled) registerControl(r);  // focusable by the joystick (page up/down, channel left/right)
    const uint16_t c = enabled ? theme::kAccent : theme::kTextFaint;
    g.drawRoundRect(r.x, r.y, r.w, r.h, 5, c);
    const int16_t cx = r.x + r.w / 2;
    const int16_t cy = r.y + r.h / 2;
    switch (arrow) {
        case Arrow::Up: g.fillTriangle(cx - 8, cy + 4, cx + 8, cy + 4, cx, cy - 5, c); break;
        case Arrow::Down: g.fillTriangle(cx - 8, cy - 4, cx + 8, cy - 4, cx, cy + 5, c); break;
        case Arrow::Left: g.fillTriangle(cx + 4, cy - 8, cx + 4, cy + 8, cx - 5, cy, c); break;
        case Arrow::Right: g.fillTriangle(cx - 4, cy - 8, cx - 4, cy + 8, cx + 5, cy, c); break;
    }
}

void signalBars(Gfx& g, int16_t x, int16_t y, int rssi, bool dim) {
    const int level = rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : rssi >= -89 ? 1 : 0;
    for (int i = 0; i < 4; ++i) {
        const int16_t h = static_cast<int16_t>(4 + i * 3);
        const uint16_t c = i < level ? (dim ? theme::kTextDim : theme::kAccent) : theme::kSeparator;
        g.fillRect(x + i * 5, y - h, 3, h, c);
    }
}

void spinner(Gfx& g, int16_t cx, int16_t cy, int16_t r, uint16_t color) {
    constexpr int n = 8;
    const int lead = static_cast<int>(millis() / 90) % n;
    for (int i = 0; i < n; ++i) {
        const float a = i * 2.0f * PI / n - PI / 2.0f;
        const int16_t x = static_cast<int16_t>(cx + cosf(a) * r);
        const int16_t y = static_cast<int16_t>(cy + sinf(a) * r);
        const int d = (lead - i + n) % n;  // 0 at the leading dot, growing behind it
        const uint16_t c = d == 0 ? color : d <= 2 ? theme::kTextDim : theme::kSeparator;
        g.fillCircle(x, y, 2, c);
    }
}

void busySpinner(Gfx& g, const Rect& header) {
    spinner(g, static_cast<int16_t>(header.x + header.w - 14), static_cast<int16_t>(header.y + header.h / 2), 6,
            theme::kAccent);
}

void icon(Gfx& g, const char* name, int16_t cx, int16_t cy, int16_t r, uint16_t c) {
    auto line = [&](float x0, float y0, float x1, float y1) {
        g.drawLine(static_cast<int>(cx + x0), static_cast<int>(cy + y0), static_cast<int>(cx + x1),
                   static_cast<int>(cy + y1), c);
    };
    if (strcmp(name, "wifi") == 0) {
        const int16_t by = static_cast<int16_t>(cy + r - 2);  // the dot sits low, arcs fan up
        g.fillCircle(cx, by, 2, c);
        for (int i = 1; i <= 3; ++i) {
            const int16_t rr = static_cast<int16_t>(i * r / 2 + 1);
            g.drawArc(cx, by, rr, static_cast<int16_t>(rr - 1), 215, 325, c);  // 270 = up
        }
    } else if (strcmp(name, "bluetooth") == 0) {
        const float q = r * 0.62f, h = r;
        line(0, -h, 0, h);           // spine
        line(0, -h, q, -h / 2);      // top to upper-right
        line(q, -h / 2, -q, h / 2);  // down-left diagonal
        line(-q, h / 2, 0, h);       // up to bottom
        line(0, h, q, h / 2);        // bottom to lower-right
        line(q, h / 2, -q, -h / 2);  // up-left diagonal
    } else if (strcmp(name, "attack") == 0) {  // a crosshair on a target
        g.drawCircle(cx, cy, r - 1, c);
        g.drawCircle(cx, cy, r / 2, c);
        g.drawFastHLine(static_cast<int16_t>(cx - r - 2), cy, static_cast<int16_t>(2 * r + 4), c);
        g.drawFastVLine(cx, static_cast<int16_t>(cy - r - 2), static_cast<int16_t>(2 * r + 4), c);
        g.fillCircle(cx, cy, 1, c);
    } else if (strcmp(name, "shield") == 0) {  // a shield with a tick
        line(0, -r, r * 0.8f, -r * 0.55f);
        line(r * 0.8f, -r * 0.55f, r * 0.55f, r * 0.5f);
        line(r * 0.55f, r * 0.5f, 0, r);
        line(0, r, -r * 0.55f, r * 0.5f);
        line(-r * 0.55f, r * 0.5f, -r * 0.8f, -r * 0.55f);
        line(-r * 0.8f, -r * 0.55f, 0, -r);
        line(-r * 0.35f, 0, -r * 0.08f, r * 0.33f);
        line(-r * 0.08f, r * 0.33f, r * 0.42f, -r * 0.35f);
    } else if (strcmp(name, "ap") == 0) {  // an access point: a base with waves
        g.fillRect(static_cast<int16_t>(cx - r / 3), static_cast<int16_t>(cy + r / 3), static_cast<int16_t>(2 * r / 3),
                   static_cast<int16_t>(r / 3), c);
        g.drawArc(cx, static_cast<int16_t>(cy + r / 3), static_cast<int16_t>(r / 2 + 1), static_cast<int16_t>(r / 2),
                  210, 330, c);
        g.drawArc(cx, static_cast<int16_t>(cy + r / 3), static_cast<int16_t>(r + 1), r, 210, 330, c);
    } else if (strcmp(name, "locate") == 0) {  // a radar / target
        g.drawCircle(cx, cy, r - 1, c);
        g.drawCircle(cx, cy, r / 2, c);
        g.fillCircle(cx, cy, 1, c);
        line(0, 0, r * 0.7f, -r * 0.7f);  // the sweep line
    } else if (strcmp(name, "system") == 0) {  // sliders
        for (int i = 0; i < 3; ++i) {
            const int16_t y = static_cast<int16_t>(cy - r + 2 + i * (r - 1));
            g.drawFastHLine(static_cast<int16_t>(cx - r), y, static_cast<int16_t>(2 * r), c);
            g.fillCircle(static_cast<int16_t>(cx - r / 2 + i * r / 2), y, 2, c);
        }
    } else if (strcmp(name, "clock") == 0) {
        g.drawCircle(cx, cy, r - 1, c);
        line(0, 0, 0, -r * 0.6f);   // minute hand, up
        line(0, 0, r * 0.45f, 0);   // hour hand, right
    } else if (strcmp(name, "sd") == 0) {  // a blue SD memory card: cut top-left corner, contact pins
        const int16_t cw = static_cast<int16_t>(r + 3);
        const int16_t x0 = static_cast<int16_t>(cx - cw / 2), y0 = static_cast<int16_t>(cy - r);
        const int16_t ch = static_cast<int16_t>(2 * r);
        const int16_t cut = static_cast<int16_t>(r >= 6 ? r / 2 : 3);
        // The body in three fills, so the top-left corner is cut without needing the background colour.
        g.fillRect(x0, static_cast<int16_t>(y0 + cut), cw, static_cast<int16_t>(ch - cut), theme::kBlue);
        g.fillRect(static_cast<int16_t>(x0 + cut), y0, static_cast<int16_t>(cw - cut), cut, theme::kBlue);
        g.fillTriangle(x0, static_cast<int16_t>(y0 + cut), static_cast<int16_t>(x0 + cut),
                       static_cast<int16_t>(y0 + cut), static_cast<int16_t>(x0 + cut), y0, theme::kBlue);
        // Contact pins along the top edge.
        const int16_t ph = static_cast<int16_t>(cut > 3 ? cut - 1 : 2);
        for (int i = 0; i < 5; ++i) {
            const int16_t px = static_cast<int16_t>(x0 + cut + 1 + i * 2);
            if (px >= x0 + cw - 1) break;
            g.fillRect(px, static_cast<int16_t>(y0 + 2), 1, ph, theme::kText);
        }
        (void)c;  // the SD card is always blue, for consistency across the UI
    } else if (strcmp(name, "info") == 0) {
        g.drawCircle(cx, cy, r - 1, c);
        g.fillCircle(cx, static_cast<int16_t>(cy - r / 2), 1, c);
        g.drawFastVLine(cx, static_cast<int16_t>(cy - r / 4 + 1), static_cast<int16_t>(r / 2 + 1), c);
    } else if (strcmp(name, "touch") == 0) {  // a tap ripple
        g.drawCircle(cx, cy, r - 1, c);
        g.fillCircle(cx, cy, 2, c);
        g.drawArc(cx, cy, r, static_cast<int16_t>(r - 1), 300, 60, c);
    } else if (strcmp(name, "monitor") == 0) {  // a waveform
        line(-r, 0, -r / 2, 0);
        line(-r / 2, 0, -r / 4, -r);
        line(-r / 4, -r, r / 8, r);
        line(r / 8, r, r / 2, 0);
        line(r / 2, 0, r, 0);
    } else if (strcmp(name, "search") == 0) {  // a magnifier
        g.drawCircle(static_cast<int16_t>(cx - r / 3), static_cast<int16_t>(cy - r / 3), static_cast<int16_t>(r * 0.6f),
                     c);
        line(r / 4, r / 4, r * 0.9f, r * 0.9f);
    } else if (strcmp(name, "device") == 0) {  // a phone
        g.drawRoundRect(static_cast<int16_t>(cx - r / 2 - 1), static_cast<int16_t>(cy - r),
                        static_cast<int16_t>(r + 2), static_cast<int16_t>(2 * r), 3, c);
        g.drawFastHLine(static_cast<int16_t>(cx - r / 2 - 1), static_cast<int16_t>(cy + r - 4),
                        static_cast<int16_t>(r + 2), c);
        g.fillCircle(cx, static_cast<int16_t>(cy + r - 2), 1, c);
    } else if (strcmp(name, "battery") == 0) {
        g.drawRoundRect(static_cast<int16_t>(cx - r), static_cast<int16_t>(cy - r / 2),
                        static_cast<int16_t>(2 * r - 2), r, 2, c);
        g.fillRect(static_cast<int16_t>(cx + r - 2), static_cast<int16_t>(cy - r / 4), 2, static_cast<int16_t>(r / 2), c);
        g.fillRect(static_cast<int16_t>(cx - r + 2), static_cast<int16_t>(cy - r / 2 + 2), r, static_cast<int16_t>(r - 4), c);
    } else if (strcmp(name, "ethernet") == 0) {  // an RJ45 plug
        const int16_t w = static_cast<int16_t>(2 * r - 2);
        const int16_t h = static_cast<int16_t>(2 * r - 4);
        const int16_t x0 = static_cast<int16_t>(cx - w / 2), y0 = static_cast<int16_t>(cy - h / 2);
        g.drawRect(x0, y0, w, h, c);
        g.fillRect(static_cast<int16_t>(cx - 2), static_cast<int16_t>(y0 - 2), 4, 2, c);  // latch tab
        for (int i = 0; i < 4; ++i) {  // contact pins
            g.drawFastVLine(static_cast<int16_t>(x0 + 3 + i * (w - 6) / 3),
                            static_cast<int16_t>(y0 + h - 4), 3, c);
        }
    } else {
        g.fillCircle(cx, cy, 2, c);
    }
}

void fitted(Gfx& g, const char* text, int16_t x, int16_t y, int16_t maxWidth) {
    char buf[48];
    strncpy(buf, text, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    size_t len = strlen(buf);
    while (len > 1 && g.textWidth(buf) > maxWidth) {
        buf[--len] = '\0';
        if (len > 3) memcpy(buf + len - 3, "...", 3);
    }
    g.drawString(buf, x, y);
}

int16_t wrapped(Gfx& g, const char* text, int16_t x, int16_t y, int16_t maxWidth, int16_t lineHeight) {
    char line[80];
    line[0] = '\0';
    const char* p = text;
    while (*p != '\0') {
        while (*p == ' ') ++p;  // skip spaces between words
        if (*p == '\0') break;
        const char* w = p;
        while (*w != '\0' && *w != ' ') ++w;
        char word[48];
        size_t wl = static_cast<size_t>(w - p);
        if (wl > sizeof(word) - 1) wl = sizeof(word) - 1;
        memcpy(word, p, wl);
        word[wl] = '\0';
        p = w;

        char trial[80];
        if (line[0] != '\0') snprintf(trial, sizeof(trial), "%s %s", line, word);
        else snprintf(trial, sizeof(trial), "%s", word);
        if (g.textWidth(trial) <= maxWidth || line[0] == '\0') {
            strncpy(line, trial, sizeof(line) - 1);
            line[sizeof(line) - 1] = '\0';
        } else {
            g.drawString(line, x, y);
            y = static_cast<int16_t>(y + lineHeight);
            strncpy(line, word, sizeof(line) - 1);
            line[sizeof(line) - 1] = '\0';
        }
    }
    if (line[0] != '\0') {
        g.drawString(line, x, y);
        y = static_cast<int16_t>(y + lineHeight);
    }
    return y;
}

}  // namespace mantis::ui::draw

namespace mantis::ui {

void agoText(uint32_t ms, char* buf, unsigned size) {
    const uint32_t s = (millis() - ms) / 1000;
    if (s < 2) snprintf(buf, size, "now");
    else if (s < 120) snprintf(buf, size, "%lu s ago", static_cast<unsigned long>(s));
    else if (s < 7200) snprintf(buf, size, "%lu min ago", static_cast<unsigned long>(s / 60));
    else snprintf(buf, size, "%lu h ago", static_cast<unsigned long>(s / 3600));
}

}  // namespace mantis::ui

#endif  // MANTIS_HAS_DISPLAY
