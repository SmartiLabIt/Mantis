// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/draw.h"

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

}  // namespace mantis::ui::draw

#endif  // MANTIS_HAS_DISPLAY
