// Mantis - tool "sysinfo": chip, memory, radios and board profile.
// Commands: info, board. Guide: docs/tools/sysinfo.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <Arduino.h>

#include <esp_arduino_version.h>

#include "core/clock.h"
#include "core/tool.h"
#include "drivers/battery.h"
#include "hal/hal.h"
#include "mantis_version.h"

namespace mantis {

namespace {

void printBytes(Output& out, const char* label, uint32_t bytes) {
    if (bytes >= 1024u * 1024u) {
        out.printf("  %-10s %.1f MB", label, bytes / (1024.0 * 1024.0));
    } else {
        out.printf("  %-10s %lu KB", label, static_cast<unsigned long>(bytes / 1024u));
    }
}

void cmdInfo(int, const char* const[], Output& out, void*) {
    const hal::SystemInfo s = hal::systemInfo();
    const hal::BoardDef& b = hal::board();

    out.printf("  %-10s %s [%s]\r\n", "Board", b.name, b.id);
    out.printf("  %-10s %s rev v%u.%u, %u core%s at %lu MHz\r\n", "Chip", s.model, s.revision / 100,
               s.revision % 100, s.cores, s.cores == 1 ? "" : "s", static_cast<unsigned long>(s.cpuMhz));
    printBytes(out, "Flash", s.flashBytes);
    out.println();
    if (s.psramBytes > 0) {
        printBytes(out, "PSRAM", s.psramBytes);
        out.printf(", %lu KB free\r\n", static_cast<unsigned long>(s.psramFreeBytes / 1024u));
    } else {
        out.printf("  %-10s none\r\n", "PSRAM");
    }
    out.printf("  %-10s %lu KB free, %lu KB at the lowest\r\n", "Heap",
               static_cast<unsigned long>(s.heapFreeBytes / 1024u),
               static_cast<unsigned long>(s.heapMinFreeBytes / 1024u));
    out.printf("  %-10s %02X:%02X:%02X:%02X:%02X:%02X\r\n", "MAC", s.mac[0], s.mac[1], s.mac[2],
               s.mac[3], s.mac[4], s.mac[5]);

    char radios[96];
    hal::capsToText(hal::caps() & (hal::CapWifi24 | hal::CapWifi5 | hal::CapBle), radios, sizeof(radios));
    out.printf("  %-10s %s\r\n", "Radios", radios);
    out.printf("  %-10s %s\r\n", "Reset", s.resetReason);

    const uint64_t secs = s.uptimeMs / 1000;
    out.printf("  %-10s %lud %02lu:%02lu:%02lu\r\n", "Uptime", static_cast<unsigned long>(secs / 86400),
               static_cast<unsigned long>(secs / 3600 % 24), static_cast<unsigned long>(secs / 60 % 60),
               static_cast<unsigned long>(secs % 60));
    char now[24];
    clock::format(now, sizeof(now));
    out.printf("  %-10s %s\r\n", "Time", now);
    if (hal::has(hal::CapBattery)) {
        const battery::Reading r = battery::read();
        if (r.present) {
            out.printf("  %-10s %.2f V, %d%%\r\n", "Battery", r.millivolts / 1000.0, r.percent);
        } else {
            out.printf("  %-10s not found\r\n", "Battery");
        }
    }
    out.printf("  %-10s ESP-IDF %s, Arduino %d.%d.%d\r\n", "Framework", s.idfVersion,
               ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH);
    out.printf("  %-10s %s, built %s\r\n", "Firmware", MANTIS_VERSION_FULL, MANTIS_BUILD_DATE);
}

void cmdBoard(int, const char* const[], Output& out, void*) {
    const hal::BoardDef& b = hal::board();
    char caps[200];
    hal::capsToText(hal::caps(), caps, sizeof(caps));
    out.printf("  %-10s %s [%s], %s\r\n", "Profile", b.name, b.id, hal::chipName(b.chip));
    out.printf("  %-10s %s\r\n", "Has", caps);
    if (b.reservedCount == 0) {
        out.printf("  %-10s not listed yet for this board\r\n", "Reserved");
        return;
    }
    out.printf("  %-10s GPIO", "Reserved");
    for (uint8_t i = 0; i < b.reservedCount; ++i) {
        out.printf("%s%d", i ? ", " : " ", b.reserved[i]);
    }
    out.println("  (flash, PSRAM, USB: do not wire)");
}

class SysInfoTool : public Tool {
public:
    const char* id() const override { return "sysinfo"; }
    const char* title() const override { return "System info"; }
    ToolCategory category() const override { return ToolCategory::System; }

    void begin(CommandTable& commands) override {
        commands.add({"info", "", "Chip, memory, radios, uptime and firmware", cmdInfo, this});
        commands.add({"board", "", "Board profile: capabilities and reserved pins", cmdBoard, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::SysInfoTool;
MANTIS_TOOL(SysInfoTool)
