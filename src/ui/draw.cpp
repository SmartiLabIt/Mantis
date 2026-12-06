// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/draw.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "ui/theme.h"

namespace mantis::ui::draw {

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
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kTextDim);
    g.drawString(key, x, y);
    g.setTextColor(theme::kText);
    g.drawString(value, x + 78, y);
}

void button(Gfx& g, const Rect& r, const char* label, bool enabled) {
    const uint16_t c = enabled ? theme::kAccent : theme::kTextFaint;
    g.drawRoundRect(r.x, r.y, r.w, r.h, 5, c);
    g.setFont(theme::kFontBold);
    g.setTextColor(c);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    g.drawString(label, r.x + r.w / 2, r.y + r.h / 2 + 1);
}

void arrowButton(Gfx& g, const Rect& r, Arrow arrow, bool enabled) {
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
