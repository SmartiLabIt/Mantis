// Mantis - screen "Diagnostics": a module health check of both boards.
//
// Two tabs - S3 and C5. Every row checks the part itself, not the board profile: a register or sector
// read, a line level, a driver that starts. The S3 tab checks this board's modules; the C5 tab shows the
// self-check the C5 runs on request (c5::requestDiag) and streams back (c5::diag), and only a report that
// arrived since the tab was opened (an old one would show a C5 that stopped answering as UP). A part the
// board profile has is always listed, so one that stops answering reads DOWN instead of vanishing. The
// Wi-Fi and Bluetooth checks start their driver or controller, which blocks, so they run on the worker
// task when the screen opens; the other checks are quick and run once a second. The tabs are focusable
// by the joystick (Up/Down moves the focus ring, OK switches tab), the same way the System info screen's
// tabs are.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include "core/wifi_radio.h"
#include "core/worker.h"
#include "drivers/i2c.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/blescan/blescan.h"
#include "tools/gps/gps.h"
#include "tools/ir/ir.h"
#include "tools/link/link.h"
#include "ui/display.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr int16_t kRowStep = 23;
constexpr uint8_t kPn532Address = 0x24;   // the PN532's I2C address
constexpr uint32_t kC5ReportMaxAgeMs = 6000;  // the C5 is asked every 2 s

enum class State : uint8_t { Down, Up, Checking };

// The Wi-Fi and Bluetooth checks, run on the worker task (starting a driver blocks). Read them only after
// worker::consumeDone() reported the job finished.
bool g_wifiOk = false;
bool g_bleOk = false;
void stackCheckJob() {
    g_wifiOk = hal::has(hal::CapWifi24) && wifiradio::selfTest();
    g_bleOk = hal::has(hal::CapBle) && blescan::controllerStarts();
}

State fromBool(bool up) { return up ? State::Up : State::Down; }

// One module line: the name on the left, a coloured dot and UP/DOWN on the right. Returns the next y.
int16_t drawRow(Gfx& g, int16_t x, int16_t y, int16_t w, const char* name, State s) {
    g.setFont(theme::kFontText);
    g.setTextDatum(lgfx::textdatum_t::middle_left);
    g.setTextColor(theme::kText);
    g.drawString(name, x, static_cast<int16_t>(y + 11));
    const uint16_t c = s == State::Up ? theme::kAccent : s == State::Down ? theme::kError : theme::kTextDim;
    const int16_t right = static_cast<int16_t>(x + w);
    // One column for the dots, clear of the widest word: DOWN is 58 px in this font.
    g.fillCircle(static_cast<int16_t>(right - 68), static_cast<int16_t>(y + 11), 3, c);
    g.setFont(theme::kFontBold);
    g.setTextDatum(lgfx::textdatum_t::middle_right);
    g.setTextColor(c);
    g.drawString(s == State::Up ? "UP" : s == State::Down ? "DOWN" : "...", right, static_cast<int16_t>(y + 11));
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
        last_ = millis();
        lastReq_ = 0;
        stacksDone_ = false;
        stacksStarted_ = worker::start(&stackCheckJob);
        checkS3();
    }

    bool update() override {
        const uint32_t now = millis();
        bool redraw = false;
        if (!stacksStarted_) {
            stacksStarted_ = worker::start(&stackCheckJob);  // another job was running: try again
        } else if (!stacksDone_ && !worker::busy()) {
            worker::consumeDone();
            stacksDone_ = true;
            redraw = true;
        }
        if (board_ == 1 && c5::available() && now - lastReq_ >= 2000) {  // keep the C5 panel live
            lastReq_ = now;
            c5::requestDiag();
        }
        if (now - last_ >= 1000) {  // the quick checks, once a second
            last_ = now;
            if (board_ == 0) checkS3();
            redraw = true;
        }
        return redraw;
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
        if (tabS3(area).contains(x, y)) {
            board_ = 0;
            checkS3();
            return true;
        }
        if (tabC5(area).contains(x, y)) {
            if (board_ != 1) {
                board_ = 1;
                c5OpenedAt_ = millis();
                lastReq_ = c5OpenedAt_;
                c5::requestDiag();
            }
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

    // The quick checks of this board's modules (each takes at most a few milliseconds).
    void checkS3() {
        touch_ = display::touchResponds();
        sd_ = sdcard::responds();
        i2c_ = i2c::linesIdle();
        nfc_ = i2c::present(kPn532Address);
        ir_ = ir::receiverResponds();
        // GPS: valid NMEA parsed in the last two seconds (not merely bytes on the line: a wrong baud
        // streams garbage that counts as "receiving" but yields no sentences).
        gps_ = gps::receiving() && gps::sentences() > 0;
    }

    // This board's modules. A part is listed when the board profile has it.
    void drawS3(Gfx& g, int16_t x, int16_t y, int16_t w) {
        const hal::BoardDef& b = hal::board();
        auto stack = [this](bool ok) { return stacksDone_ ? fromBool(ok) : State::Checking; };
        y = drawRow(g, x, y, w, "Display", fromBool(display::ready()));
        if (hal::has(hal::CapTouch)) y = drawRow(g, x, y, w, "Touch", fromBool(touch_));
        if (hal::has(hal::CapSdCard)) y = drawRow(g, x, y, w, "SD card", fromBool(sd_));
        if (b.i2c.sda != hal::kNoPin) y = drawRow(g, x, y, w, "I2C bus", fromBool(i2c_));
        if (b.nfc.irq != hal::kNoPin || b.nfc.rst != hal::kNoPin) y = drawRow(g, x, y, w, "NFC", fromBool(nfc_));
        if (b.ir.rx != hal::kNoPin) y = drawRow(g, x, y, w, "Infrared", fromBool(ir_));
        if (gps::begun()) y = drawRow(g, x, y, w, "GPS", fromBool(gps_));
        if (hal::has(hal::CapWifi24)) y = drawRow(g, x, y, w, "Wi-Fi", stack(g_wifiOk));
        if (hal::has(hal::CapBle)) y = drawRow(g, x, y, w, "BLE", stack(g_bleOk));
        if (c5::available()) y = drawRow(g, x, y, w, "Link to C5", fromBool(c5::linkUp()));
    }

    // The C5's modules, from a report it streamed back since the tab was opened.
    void drawC5(Gfx& g, int16_t x, int16_t y, int16_t w) {
        const uint32_t sinceOpen = millis() - c5OpenedAt_;
        const bool fresh = c5::diagValid() && c5::diagAgeMs() < sinceOpen && c5::diagAgeMs() < kC5ReportMaxAgeMs;
        if (!fresh) {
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
        for (uint8_t i = 0; i < d.count; ++i)
            y = drawRow(g, x, y, w, d.items[i].name, fromBool(d.items[i].up != 0));
    }

    uint8_t board_ = 0;  // 0 = S3, 1 = C5
    uint32_t last_ = 0;
    uint32_t lastReq_ = 0;
    uint32_t c5OpenedAt_ = 0;
    bool stacksStarted_ = false;
    bool stacksDone_ = false;
    bool touch_ = false;
    bool sd_ = false;
    bool i2c_ = false;
    bool nfc_ = false;
    bool ir_ = false;
    bool gps_ = false;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::DiagnosticsScreen;
MANTIS_SCREEN(DiagnosticsScreen)

#endif  // MANTIS_HAS_DISPLAY
