// Mantis - screen "NFC": read a 13.56 MHz contactless tag with the PN532.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/nfc/nfc.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class NfcScreen : public Screen {
public:
    const char* title() const override { return "NFC"; }
    const char* subtitle() const override { return "Read 13.56 MHz tags (PN532)"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return ""; }  // flat list with the other modules
    const char* icon() const override { return "device"; }
    uint32_t requiredCaps() const override { return hal::CapNfc; }
    uint16_t order() const override { return 120; }

    void enter() override { nfc::start(); }
    void leave() override { nfc::stop(); }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 250) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("NFC reader", x, static_cast<int16_t>(a.y + 8));

        if (!nfc::begun()) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kError);
            draw::wrapped(g, "No PN532 on the I2C bus. Check the module's DIP switches are set to I2C "
                             "and 3.3 V / GND.",
                          x, static_cast<int16_t>(a.y + a.h / 2 - 20),
                          static_cast<int16_t>(a.w - 2 * x), 18);
            return;
        }

        const nfc::Card* c = nfc::last();
        if (c == nullptr) {
            draw::spinner(g, a.x + a.w / 2, a.y + a.h / 2 - 20, 14, theme::kAccent);
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            g.drawString("Present a tag", a.x + a.w / 2, a.y + a.h / 2 + 18);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString("hold a card near the reader", a.x + a.w / 2, a.y + a.h / 2 + 40);
            return;
        }

        // The most recent tag.
        int16_t y = static_cast<int16_t>(a.y + 40);
        char uidbuf[32];
        nfc::formatUid(c->uid, c->uidLen, uidbuf, sizeof(uidbuf));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("UID", x, y);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        draw::fitted(g, uidbuf, x, static_cast<int16_t>(y + 14), static_cast<int16_t>(a.w - 2 * x));
        y += 40;
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("Type", x, y);
        g.setTextColor(theme::kText);
        draw::fitted(g, nfc::tagTypeName(c->sak, c->atqa), x, static_cast<int16_t>(y + 14),
                     static_cast<int16_t>(a.w - 2 * x));
        y += 40;
        char line[40];
        snprintf(line, sizeof(line), "SAK 0x%02X   ATQA 0x%04X   %u bytes", c->sak, c->atqa, c->uidLen);
        g.setTextColor(theme::kTextDim);
        g.drawString(line, x, y);
        y += 20;
        snprintf(line, sizeof(line), "%d tag%s seen - present another", nfc::count(),
                 nfc::count() == 1 ? "" : "s");
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, line, x, static_cast<int16_t>(a.y + a.h - 20), static_cast<int16_t>(a.w - 2 * x));
    }

private:
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::NfcScreen;
MANTIS_SCREEN(NfcScreen)

#endif  // MANTIS_HAS_DISPLAY
