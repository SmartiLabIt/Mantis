// Mantis - screen "TOTP": the two-factor codes of the saved accounts, with the seconds left.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "core/clock.h"
#include "tools/totp/auth.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class TotpScreen : public Screen {
public:
    const char* title() const override { return "TOTP"; }
    const char* subtitle() const override { return "Two-factor codes"; }
    const char* group() const override { return "Utilities"; }
    const char* icon() const override { return "clock"; }
    uint16_t order() const override { return 20; }

    bool update() override {
        const uint32_t now = millis();
        if (now - last_ < 1000) return false;
        last_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        const int16_t x = 12;
        int16_t y = static_cast<int16_t>(area.y + 12);

        if (auth::count() == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "No accounts. Add one from the console: totp add <name> <base32-secret>. "
                             "The secret is the key the service shows when you set up 2FA.",
                          x, y, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }
        if (!clock::valid()) {
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kWarning);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("Set the clock first", x, y);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            draw::wrapped(g, "The codes depend on the time. Set it in System -> Settings -> Clock.", x,
                          y + 26, static_cast<int16_t>(area.w - 2 * x), 18);
            return;
        }

        // Countdown bar across the top.
        const int left = auth::secondsLeft();
        const int16_t bw = static_cast<int16_t>(area.w - 2 * x);
        const uint16_t col = left <= 5 ? theme::kWarning : theme::kAccent;
        g.drawRoundRect(x, y, bw, 8, 3, theme::kSeparator);
        const int16_t fill = static_cast<int16_t>((bw - 4) * left / 30);
        if (fill > 0) g.fillRoundRect(x + 2, y + 2, fill, 4, 2, col);
        y += 18;

        const int n = auth::count();
        const int16_t rowH = 30;
        for (int i = 0; i < n && y + rowH <= area.y + area.h; ++i) {
            const int32_t c = auth::code(i);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            draw::fitted(g, auth::name(i), x, static_cast<int16_t>(y + rowH / 2),
                         static_cast<int16_t>(area.w - 2 * x - 112));
            char code[12];
            if (c >= 0) snprintf(code, sizeof(code), "%03ld %03ld", (long)(c / 1000), (long)(c % 1000));
            else snprintf(code, sizeof(code), "------");
            g.setFont(theme::kFontBold);
            g.setTextColor(c >= 0 ? theme::kAccent : theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.drawString(code, static_cast<int16_t>(area.w - x), static_cast<int16_t>(y + rowH / 2));
            g.drawFastHLine(x, static_cast<int16_t>(y + rowH - 1), bw, theme::kSeparator);
            y += rowH;
        }
    }

private:
    uint32_t last_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::TotpScreen;
MANTIS_SCREEN(TotpScreen)

#endif  // MANTIS_HAS_DISPLAY
