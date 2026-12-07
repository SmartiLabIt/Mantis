// Mantis - screen "System info": the data of the console command 'info', on the display.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>

#include "hal/hal.h"
#include "mantis_version.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

class SysInfoScreen : public Screen {
public:
    const char* title() const override { return "System info"; }
    const char* subtitle() const override { return "Chip, memory, firmware"; }
    const char* shortTitle() const override { return "System"; }
    const char* icon() const override { return "info"; }
    const char* section() const override { return "Diagnostics"; }
    uint16_t order() const override { return 10; }

    void enter() override { last_ = 0; }

    bool update() override {  // once a second: uptime and free memory change
        const uint32_t now = millis();
        if (now - last_ < 1000) return false;
        last_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        const hal::SystemInfo s = hal::systemInfo();
        const hal::BoardDef& b = hal::board();
        char v[48];
        int16_t y = area.y + 10;
        const int16_t x = 12;
        constexpr int16_t kStep = 21;

        draw::keyValue(g, x, y, "Board", b.id);
        y += kStep;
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
        if (s.psramBytes > 0) {
            snprintf(v, sizeof(v), "%lu MB, %lu KB free", static_cast<unsigned long>(s.psramBytes >> 20),
                     static_cast<unsigned long>(s.psramFreeBytes >> 10));
        } else {
            snprintf(v, sizeof(v), "none");
        }
        draw::keyValue(g, x, y, "PSRAM", v);
        y += kStep;
        snprintf(v, sizeof(v), "%lu KB free", static_cast<unsigned long>(s.heapFreeBytes >> 10));
        draw::keyValue(g, x, y, "Heap", v);
        y += kStep;
        snprintf(v, sizeof(v), "%02X:%02X:%02X:%02X:%02X:%02X", s.mac[0], s.mac[1], s.mac[2], s.mac[3],
                 s.mac[4], s.mac[5]);
        draw::keyValue(g, x, y, "MAC", v);
        y += kStep;
        snprintf(v, sizeof(v), "%s%s%s", hal::has(hal::CapWifi24) ? "Wi-Fi 2.4" : "",
                 hal::has(hal::CapWifi5) ? " + 5 GHz" : (hal::has(hal::CapWifi24) ? " GHz" : ""),
                 hal::has(hal::CapBle) ? ", BLE" : "");
        draw::keyValue(g, x, y, "Radios", v);
        y += kStep;
        draw::keyValue(g, x, y, "Reset", s.resetReason);
        y += kStep;
        const uint64_t secs = s.uptimeMs / 1000;
        snprintf(v, sizeof(v), "%lud %02lu:%02lu:%02lu", static_cast<unsigned long>(secs / 86400),
                 static_cast<unsigned long>(secs / 3600 % 24), static_cast<unsigned long>(secs / 60 % 60),
                 static_cast<unsigned long>(secs % 60));
        draw::keyValue(g, x, y, "Uptime", v);
        y += kStep;
        draw::keyValue(g, x, y, "Firmware", MANTIS_VERSION_FULL);
        y += kStep;
        draw::keyValue(g, x, y, "Built", MANTIS_BUILD_DATE);
    }

private:
    uint32_t last_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::SysInfoScreen;
MANTIS_SCREEN(SysInfoScreen)

#endif  // MANTIS_HAS_DISPLAY
