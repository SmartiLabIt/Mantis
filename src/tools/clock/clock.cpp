// Mantis - tool "clock": date, time and time zone, and the real-time clock that keeps them.
// Command: time. Guide: docs/tools/clock.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <Arduino.h>

#include <cstdio>
#include <cstdlib>

#include "core/clock.h"
#include "core/tool.h"
#include "drivers/rtc.h"
#include "hal/hal.h"

namespace mantis {

namespace {

void printTime(Output& out) {
    char now[24];
    clock::format(now, sizeof(now));
    out.printf("  %-10s %s\r\n", "Time", now);
    const int preset = clock::currentZonePreset();
    if (preset >= 0) {
        out.printf("  %-10s %s  (%s)\r\n", "Zone", clock::zonePreset(preset).name, clock::zone());
    } else {
        out.printf("  %-10s %s\r\n", "Zone", clock::zone());
    }
    out.printf("  %-10s %s\r\n", "Source", clock::sourceName(clock::source()));
    if (hal::has(hal::CapRtc)) {
        float c = 0;
        const bool lost = rtc::lostTime();
        if (rtc::temperature(c)) {
            out.printf("  %-10s DS3231, %s, %.2f C\r\n", "RTC", lost ? "time lost (set it)" : "running", c);
        } else {
            out.printf("  %-10s DS3231, does not answer\r\n", "RTC");
        }
    } else {
        out.printf("  %-10s none: the time is lost at every restart\r\n", "RTC");
    }
}

void usage(Output& out) {
    out.println("usage: time                                   date, time, zone, clock");
    out.println("       time set YYYY-MM-DD HH:MM[:SS]         local date and time");
    out.println("       time set @<unix seconds>               UTC (tools/settime.py)");
    out.println("       time zones                             the ready-made time zones");
    out.println("       time zone <number>                     one of them");
    out.println("       time zone <POSIX TZ>                   any other, e.g. CET-1CEST,M3.5.0,M10.5.0/3");
}

void cmdTime(int argc, const char* const argv[], Output& out, void*) {
    if (argc == 1) {
        printTime(out);
        return;
    }
    if (equalsIgnoreCase(argv[1], "set") && argc >= 3) {
        bool ok = false;
        if (argv[2][0] == '@') {
            char* end = nullptr;
            const long long secs = strtoll(argv[2] + 1, &end, 10);
            ok = end != nullptr && *end == '\0' && clock::setUtc(static_cast<time_t>(secs));
        } else if (argc >= 4) {
            int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
            const int nd = sscanf(argv[2], "%d-%d-%d", &y, &mo, &d);
            const int nt = sscanf(argv[3], "%d:%d:%d", &h, &mi, &s);
            ok = nd == 3 && nt >= 2 && clock::setLocal(y, mo, d, h, mi, s);
        }
        if (!ok) {
            out.println("  not set: check the date (2025 or later) and the format");
            usage(out);
            return;
        }
        printTime(out);
        return;
    }
    if (equalsIgnoreCase(argv[1], "zones")) {
        const int current = clock::currentZonePreset();
        for (int i = 0; i < clock::zonePresetCount(); ++i) {
            const clock::ZonePreset& z = clock::zonePreset(i);
            out.printf("  %2d %c %-17s %-31s %s\r\n", i + 1, i == current ? '*' : ' ', z.name, z.places, z.posix);
        }
        out.println("  time zone <number> chooses one");
        return;
    }
    if (equalsIgnoreCase(argv[1], "zone") && argc >= 3) {
        char* end = nullptr;
        const long n = strtol(argv[2], &end, 10);
        const bool isNumber = end != argv[2] && *end == '\0';
        bool ok;
        if (isNumber) {
            ok = n >= 1 && n <= clock::zonePresetCount() && clock::setZone(clock::zonePreset(n - 1).posix);
        } else {
            ok = clock::setZone(argv[2]);
        }
        if (!ok) {
            out.println("  not a valid zone: a number from 'time zones', or a POSIX TZ string");
            return;
        }
        printTime(out);
        return;
    }
    usage(out);
}

class ClockTool : public Tool {
public:
    const char* id() const override { return "clock"; }
    const char* title() const override { return "Clock"; }
    ToolCategory category() const override { return ToolCategory::System; }

    void begin(CommandTable& commands) override {
        commands.add({"time", "[set <date> <time> | set @<unix> | zones | zone <n|TZ>]",
                      "Date and time: show, set, time zone", cmdTime, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::ClockTool;
MANTIS_TOOL(ClockTool)
