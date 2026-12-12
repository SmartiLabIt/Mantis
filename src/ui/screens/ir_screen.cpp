// Mantis - screen "Infrared": the IR module. This first cut shows a live receiver-activity indicator
// (point any remote at the receiver to check the wiring) and the planned actions; capture to SD,
// replay, a saved-remote library and a universal power-off sweep land here as they are built.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "tools/ir/ir.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class IrScreen : public Screen {
public:
    const char* title() const override { return "Infrared"; }
    const char* subtitle() const override { return "Capture and replay remotes"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Infrared"; }  // its own entry under Modules
    const char* icon() const override { return "monitor"; }
    uint32_t requiredCaps() const override { return hal::CapInfrared; }
    uint16_t order() const override { return 130; }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 100) return false;  // ~10 Hz so the activity dot is responsive
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Infrared", x, static_cast<int16_t>(a.y + 8));

        char pins[40];
        snprintf(pins, sizeof(pins), "RX GPIO %d   TX GPIO %d", ir::rxPin(), ir::txPin());
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString(pins, x, static_cast<int16_t>(a.y + 30));

        // Live activity indicator: a dot that lights when the receiver sees an IR carrier.
        const bool act = ir::activity();
        const int16_t cx = static_cast<int16_t>(a.x + a.w / 2);
        const int16_t cy = static_cast<int16_t>(a.y + 92);
        g.fillCircle(cx, cy, 24, act ? theme::kAccent : theme::kPanel);
        g.drawCircle(cx, cy, 24, act ? theme::kAccent : theme::kSeparator);
        g.setFont(theme::kFontText);
        g.setTextColor(act ? theme::kAccent : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(act ? "SIGNAL" : "idle", cx, static_cast<int16_t>(cy + 44));

        char marks[32];
        snprintf(marks, sizeof(marks), "marks seen: %lu", static_cast<unsigned long>(ir::bursts()));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString(marks, cx, static_cast<int16_t>(cy + 66));

        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::wrapped(g, "Point a remote at the receiver to test the wiring.", x,
                      static_cast<int16_t>(a.y + a.h - 70), static_cast<int16_t>(a.w - 2 * x), 16);
        g.setTextColor(theme::kSeparator);
        draw::wrapped(g, "Coming: Learn & save, Replay, Library, Universal off.", x,
                      static_cast<int16_t>(a.y + a.h - 36), static_cast<int16_t>(a.w - 2 * x), 16);
    }

private:
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::IrScreen;
MANTIS_SCREEN(IrScreen)

#endif  // MANTIS_HAS_DISPLAY
