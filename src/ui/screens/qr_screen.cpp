// Mantis - screen "QR code": show the current QR code (set with the console `qr` command).
//
// Uses the display library's built-in QR renderer (LovyanGFX qrcode), which picks the version to fit
// the text and draws the quiet zone.
//
// SPDX-License-Identifier: GPL-3.0-only
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <algorithm>

#include "tools/qrcode/qr.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class QrScreen : public Screen {
public:
    const char* title() const override { return "QR code"; }
    const char* subtitle() const override { return "Share a link or Wi-Fi"; }
    const char* section() const override { return "Utilities"; }
    const char* icon() const override { return "device"; }
    uint16_t order() const override { return 10; }

    void enter() override {
        if (!qr::has()) qr::set("https://smartilab.it");  // something useful out of the box
    }

    void draw(Gfx& g, const Rect& area) override {
        if (!qr::has()) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::wrapped(g, "Set the text from the console: qr <text> - a URL, or "
                             "WIFI:T:WPA;S:<ssid>;P:<pass>;; to share a network you own.",
                          area.x + 12, area.y + 16, static_cast<int16_t>(area.w - 24), 18);
            return;
        }

        const int16_t capH = 26;  // room for the caption below
        const int16_t side = static_cast<int16_t>(std::min<int>(area.w - 16, area.h - capH - 12));
        const int16_t ox = static_cast<int16_t>(area.x + (area.w - side) / 2);
        const int16_t oy = static_cast<int16_t>(area.y + 8);
        g.qrcode(qr::text(), ox, oy, side, 1, true);  // auto-version, with a quiet-zone margin

        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::bottom_center);
        draw::fitted(g, qr::text(), static_cast<int16_t>(area.x + area.w / 2),
                     static_cast<int16_t>(area.y + area.h - 6), static_cast<int16_t>(area.w - 16));
    }
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::QrScreen;
MANTIS_SCREEN(QrScreen)

#endif  // MANTIS_HAS_DISPLAY
