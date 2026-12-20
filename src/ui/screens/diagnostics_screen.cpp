// Mantis - screen "Diagnostics": a quick module health check of both boards.
//
// Two tabs - S3 and C5. The S3 tab lists this board's modules with an UP (green) / DOWN (red) badge,
// checked locally. The C5 tab asks the C5 over the link (c5::requestDiag) and shows the report it
// streams back (c5::diag). The list is read-only; the two tabs are focusable by the joystick (Up/Down
// moves the focus ring, OK switches tab), the same way the System info screen's tabs are.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include "drivers/i2c.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/gps/gps.h"
#include "tools/ir/ir.h"
#include "tools/link/link.h"
#include "tools/nfc/nfc.h"
#include "ui/display.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr int16_t kRowStep = 23;

// One module line: the name on the left, a coloured dot and UP/DOWN on the right. Returns the next y.
int16_t drawRow(Gfx& g, int16_t x, int16_t y, int16_t w, const char* name, bool up) {
    g.setFont(theme::kFontText);
    g.setTextDatum(lgfx::textdatum_t::middle_left);
    g.setTextColor(theme::kText);
    g.drawString(name, x, static_cast<int16_t>(y + 11));
    const uint16_t c = up ? theme::kAccent : theme::kError;
    const int16_t right = static_cast<int16_t>(x + w);
    g.fillCircle(static_cast<int16_t>(right - 52), static_cast<int16_t>(y + 11), 3, c);
    g.setFont(theme::kFontBold);
    g.setTextDatum(lgfx::textdatum_t::middle_right);
    g.setTextColor(c);
    g.drawString(up ? "UP" : "DOWN", right, static_cast<int16_t>(y + 11));
    g.drawFastHLine(x, static_cast<int16_t>(y + kRowStep - 1), w, theme::kSeparator);
    return static_cast<int16_t>(y + kRowStep);
}

class DiagnosticsScreen : public Screen {
public:
    const char* title() const override { return "Diagnostics"; }
    const char* subtitle() const override { return "Module health, both boards"; }
    const char* shortTitle() const override { return "Diag"; }
    const char* icon() const override { return "system"; }
    const char* section() const override { return "Diagnostics"; }  // a single-tool function: opens directly
    uint16_t order() const override { return 15; }

    void enter() override {
        board_ = 0;  // start on the S3
        last_ = 0;
        lastReq_ = 0;
    }

    bool update() override {  // once a second: the statuses change (GPS, SD, link)
        const uint32_t now = millis();
        if (now - last_ < 1000) return false;
        last_ = now;
        if (board_ == 1 && c5::available() && now - lastReq_ > 2000) {  // keep the C5 panel live
            lastReq_ = now;
            c5::requestDiag();
        }
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        const int16_t x = 12;
        const int16_t w = static_cast<int16_t>(area.w - 24);

        int16_t y;
        if (c5::available()) {
            drawTab(g, tabS3(area), "S3", board_ == 0);
            drawTab(g, tabC5(area), "C5", board_ == 1);
            draw::addControl(tabS3(area));  // reachable by the joystick focus ring (Up/Down + OK)
            draw::addControl(tabC5(area));
            y = static_cast<int16_t>(area.y + 42);
        } else {
            board_ = 0;  // single board: no tabs
            y = static_cast<int16_t>(area.y + 10);
        }

        if (board_ == 0) drawS3(g, x, y, w);
        else drawC5(g, x, y, w);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        if (!c5::available()) return false;  // single board: nothing to switch
        if (tabS3(area).contains(x, y)) { board_ = 0; return true; }
        if (tabC5(area).contains(x, y)) {
            board_ = 1;
            if (!c5::diagValid()) c5::requestDiag();
            return true;
        }
        // Swallow taps in the tab band so an empty-space tap there does not fall through to "back".
        if (y < static_cast<int16_t>(area.y + 36)) return true;
        return false;
    }

private:
    Rect tabS3(const Rect& a) const { return {12, static_cast<int16_t>(a.y + 8), 100, 24}; }
    Rect tabC5(const Rect& a) const {
        return {static_cast<int16_t>(a.w - 112), static_cast<int16_t>(a.y + 8), 100, 24};
    }

    void drawTab(Gfx& g, const Rect& r, const char* label, bool active) {
        g.fillRoundRect(r.x, r.y, r.w, r.h, 4, active ? theme::kAccent : theme::kPanel);
        g.setFont(theme::kFontBold);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.setTextColor(active ? theme::kBackground : theme::kTextDim);
        g.drawString(label, static_cast<int16_t>(r.x + r.w / 2), static_cast<int16_t>(r.y + r.h / 2));
    }

    // This board's modules, checked locally. Optional peripherals are listed only when the board has
    // them (their tool is begun), so a board without one does not show a misleading "DOWN".
    void drawS3(Gfx& g, int16_t x, int16_t y, int16_t w) {
        y = drawRow(g, x, y, w, "Display", display::ready());
        y = drawRow(g, x, y, w, "Touch", hal::has(hal::CapTouch));
        y = drawRow(g, x, y, w, "SD card", sdcard::mounted());
        y = drawRow(g, x, y, w, "I2C bus", i2c::ready());
        if (nfc::begun()) y = drawRow(g, x, y, w, "NFC", true);
        if (ir::begun()) y = drawRow(g, x, y, w, "Infrared", true);
        // GPS is UP only when valid NMEA is parsed (not merely bytes on the line: a wrong baud streams
        // garbage that counts as "receiving" but yields no sentences).
        if (gps::begun()) y = drawRow(g, x, y, w, "GPS", gps::receiving() && gps::sentences() > 0);
        y = drawRow(g, x, y, w, "Wi-Fi", hal::has(hal::CapWifi24));
        y = drawRow(g, x, y, w, "BLE", hal::has(hal::CapBle));
        if (c5::available()) y = drawRow(g, x, y, w, "Link to C5", c5::linkUp());
    }

    // The C5's modules, from the report it streamed back over the link.
    void drawC5(Gfx& g, int16_t x, int16_t y, int16_t w) {
        if (!c5::diagValid()) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(c5::linkUp() ? "Asking the C5 for its modules..." : "C5 not responding", x,
                         static_cast<int16_t>(y + 2));
            return;
        }
        const link::DiagReport& d = c5::diag();
        if (d.count == 0) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("No modules reported", x, static_cast<int16_t>(y + 2));
            return;
        }
        for (uint8_t i = 0; i < d.count; ++i) y = drawRow(g, x, y, w, d.items[i].name, d.items[i].up != 0);
    }

    uint8_t board_ = 0;  // 0 = S3, 1 = C5
    uint32_t last_ = 0;
    uint32_t lastReq_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::DiagnosticsScreen;
MANTIS_SCREEN(DiagnosticsScreen)

#endif  // MANTIS_HAS_DISPLAY
