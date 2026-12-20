// Mantis - screen "System info": the link, and the hardware of both boards (S3 and C5).
//
// A Link status line, then two tabs - S3 and C5 - that show each board's chip, memory, radios,
// uptime and firmware. The S3's data is local (hal::systemInfo); the C5's arrives over the link
// (c5::peerInfo, requested while its tab is open). Mirrors the console 'info' and 'link'.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "mantis_version.h"
#include "tools/link/link.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr int16_t kStep = 20;

void uptimeText(uint32_t secs, char* v, size_t n) {
    snprintf(v, n, "%lud %02lu:%02lu:%02lu", static_cast<unsigned long>(secs / 86400),
             static_cast<unsigned long>(secs / 3600 % 24), static_cast<unsigned long>(secs / 60 % 60),
             static_cast<unsigned long>(secs % 60));
}

void radiosText(bool w24, bool w5, bool ble, char* v, size_t n) {
    snprintf(v, n, "%s%s%s", w24 ? "Wi-Fi 2.4" : "", w5 ? " + 5 GHz" : (w24 ? " GHz" : ""),
             ble ? ", BLE" : "");
}

class SysInfoScreen : public Screen {
public:
    const char* title() const override { return "System info"; }
    const char* subtitle() const override { return "Link, and the two boards"; }
    const char* shortTitle() const override { return "System"; }
    const char* icon() const override { return "info"; }
    const char* section() const override { return "System info"; }  // a single-tool function: opens directly
    uint16_t order() const override { return 10; }

    void enter() override {
        board_ = 0;  // start on the S3
        last_ = 0;
        if (c5::available()) c5::requestInfo();
    }

    bool update() override {  // once a second: uptime, heap, link figures change
        const uint32_t now = millis();
        if (now - last_ < 1000) return false;
        last_ = now;
        if (board_ == 1 && c5::available() && now - lastReq_ > 2000) {  // keep the C5 panel live
            lastReq_ = now;
            c5::requestInfo();
        }
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        const int16_t x = 12;
        drawLink(g, x, static_cast<int16_t>(area.y + 8), area.w);

        int16_t y;
        if (c5::available()) {
            drawTab(g, tabS3(area), "S3", board_ == 0);
            drawTab(g, tabC5(area), "C5", board_ == 1);
            draw::addControl(tabS3(area));  // reachable by the joystick focus ring (Up/Down + OK)
            draw::addControl(tabC5(area));
            y = static_cast<int16_t>(area.y + 62);
        } else {
            board_ = 0;  // single board: no tabs
            y = static_cast<int16_t>(area.y + 36);
        }

        if (board_ == 0) drawS3(g, x, y);
        else drawC5(g, x, y);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        // Swallow taps on the Link line (the top strip): it overlaps the framework's forgiving "back"
        // zone (just under the status bar, on the left), so without this a tap there would go back.
        if (y < static_cast<int16_t>(area.y + 30)) return true;
        if (!c5::available()) return false;
        if (tabS3(area).contains(x, y)) { board_ = 0; return true; }
        if (tabC5(area).contains(x, y)) {
            board_ = 1;
            if (!c5::peerInfoValid()) c5::requestInfo();
            return true;
        }
        return false;
    }

private:
    Rect tabS3(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + 32), 100, 24};
    }
    Rect tabC5(const Rect& a) const {
        return {static_cast<int16_t>(a.w - 112), static_cast<int16_t>(a.y + 32), 100, 24};
    }

    void drawTab(Gfx& g, const Rect& r, const char* label, bool active) {
        g.fillRoundRect(r.x, r.y, r.w, r.h, 4, active ? theme::kAccent : theme::kPanel);
        g.setFont(theme::kFontBold);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.setTextColor(active ? theme::kBackground : theme::kTextDim);
        g.drawString(label, static_cast<int16_t>(r.x + r.w / 2), static_cast<int16_t>(r.y + r.h / 2));
    }

    void drawLink(Gfx& g, int16_t x, int16_t y, int16_t w) {
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kTextDim);
        g.drawString("Link", x, y);
        if (!c5::available()) {
            g.drawString("single board (no C5)", static_cast<int16_t>(x + 42), y);
            return;
        }
        const bool up = c5::linkUp();
        g.setFont(theme::kFontBold);
        g.setTextColor(up ? theme::kAccent : theme::kError);
        g.drawString(up ? "UP" : "down", static_cast<int16_t>(x + 42), y);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        char v[40];
        snprintf(v, sizeof(v), "ping %lu  pong %lu", static_cast<unsigned long>(c5::pingSent()),
                 static_cast<unsigned long>(c5::pongRecv()));
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(v, static_cast<int16_t>(w - 12), y);
    }

    void drawS3(Gfx& g, int16_t x, int16_t y) {
        const hal::SystemInfo s = hal::systemInfo();
        char v[48];
        snprintf(v, sizeof(v), "%s rev %u.%u", s.model, s.revision / 100, s.revision % 100);
        draw::keyValue(g, x, y, "Chip", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u core%s, %lu MHz", s.cores, s.cores == 1 ? "" : "s",
                 static_cast<unsigned long>(s.cpuMhz));
        draw::keyValue(g, x, y, "CPU", v);
        y += kStep;
        snprintf(v, sizeof(v), "%lu MB", static_cast<unsigned long>(s.flashBytes >> 20));
        draw::keyValue(g, x, y, "Flash", v);
        y += kStep;
        if (s.psramBytes > 0)
            snprintf(v, sizeof(v), "%lu MB, %lu KB free", static_cast<unsigned long>(s.psramBytes >> 20),
                     static_cast<unsigned long>(s.psramFreeBytes >> 10));
        else
            snprintf(v, sizeof(v), "none");
        draw::keyValue(g, x, y, "PSRAM", v);
        y += kStep;
        snprintf(v, sizeof(v), "%lu KB free", static_cast<unsigned long>(s.heapFreeBytes >> 10));
        draw::keyValue(g, x, y, "Heap", v);
        y += kStep;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", s.mac[0], s.mac[1], s.mac[2], s.mac[3],
                 s.mac[4], s.mac[5]);
        draw::keyValue(g, x, y, "MAC", v);
        y += kStep;
        radiosText(hal::has(hal::CapWifi24), hal::has(hal::CapWifi5), hal::has(hal::CapBle), v, sizeof(v));
        draw::keyValue(g, x, y, "Radios", v);
        y += kStep;
        uptimeText(static_cast<uint32_t>(s.uptimeMs / 1000), v, sizeof(v));
        draw::keyValue(g, x, y, "Uptime", v);
        y += kStep;
        draw::keyValue(g, x, y, "Firmware", MANTIS_VERSION_FULL);
    }

    void drawC5(Gfx& g, int16_t x, int16_t y) {
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (!c5::peerInfoValid()) {
            g.setTextColor(theme::kTextDim);
            g.drawString(c5::linkUp() ? "Requesting the C5's info..." : "C5 not responding",
                         x, static_cast<int16_t>(y + 2));
            return;
        }
        const link::PeerInfo& p = c5::peerInfo();
        char v[48];
        snprintf(v, sizeof(v), "%s rev %u.%u", p.model, p.revision / 100, p.revision % 100);
        draw::keyValue(g, x, y, "Chip", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u core%s, %u MHz", p.cores, p.cores == 1 ? "" : "s", p.cpuMhz);
        draw::keyValue(g, x, y, "CPU", v);
        y += kStep;
        snprintf(v, sizeof(v), "%u MB", p.flashMB);
        draw::keyValue(g, x, y, "Flash", v);
        y += kStep;
        if (p.psramMB > 0) snprintf(v, sizeof(v), "%u MB", p.psramMB);
        else snprintf(v, sizeof(v), "none");
        draw::keyValue(g, x, y, "PSRAM", v);
        y += kStep;
        snprintf(v, sizeof(v), "%lu KB free, min %lu", static_cast<unsigned long>(p.heapFreeKB),
                 static_cast<unsigned long>(p.heapMinKB));
        draw::keyValue(g, x, y, "Heap", v);
        y += kStep;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", p.mac[0], p.mac[1], p.mac[2], p.mac[3],
                 p.mac[4], p.mac[5]);
        draw::keyValue(g, x, y, "MAC", v);
        y += kStep;
        radiosText(p.caps & 1, p.caps & 2, p.caps & 4, v, sizeof(v));
        draw::keyValue(g, x, y, "Radios", v);
        y += kStep;
        uptimeText(p.uptimeS, v, sizeof(v));
        draw::keyValue(g, x, y, "Uptime", v);
        y += kStep;
        draw::keyValue(g, x, y, "Firmware", p.firmware);
    }

    uint8_t board_ = 0;  // 0 = S3, 1 = C5
    uint32_t last_ = 0;
    uint32_t lastReq_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::SysInfoScreen;
MANTIS_SCREEN(SysInfoScreen)

#endif  // MANTIS_HAS_DISPLAY
