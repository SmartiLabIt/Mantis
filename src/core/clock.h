// Mantis - date and time.
//
// At start the time comes from the real-time clock, if the board has one and it was set. It can
// be set from the console (tool "clock") or the Clock screen, which also set the real-time clock.
// The system time is UTC; the time zone, a POSIX TZ string, is saved and applied when shown.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <time.h>

namespace mantis::clock {

enum class Source { None, Rtc, Manual };  // Manual: set from the console or the Clock screen

// Loads the time zone and reads the real-time clock. Call after hal::begin().
void begin();

// True once the time is known.
bool valid();
Source source();
const char* sourceName(Source s);

// Sets the time, and the real-time clock if there is one. False if the time is not plausible
// (before 2025) or the real-time clock refused it.
bool setUtc(time_t utc);
// The same from a local date and time, in the current time zone.
bool setLocal(int year, int month, int day, int hour, int minute, int second);

// Time zone, POSIX TZ format, e.g. "CET-1CEST,M3.5.0,M10.5.0/3"; saved across restarts.
bool setZone(const char* posix);
const char* zone();

// Ready-made time zones, for the screen and the console: any other POSIX TZ string works too.
struct ZonePreset {
    const char* name;    // "Central Europe"
    const char* places;  // "Italy, Germany, France, Spain"
    const char* posix;
};
int zonePresetCount();
const ZonePreset& zonePreset(int index);
// Index of the preset matching the current zone, or -1 for a custom one.
int currentZonePreset();

// Local time; false while the time is unknown.
bool local(struct tm& out);

// "2026-12-05 21:34:07" local, or "time not set".
void format(char* buf, size_t size);
// For file names: "20261205-213407", or "boot-<seconds since start>" while the time is unknown.
void stamp(char* buf, size_t size);

}  // namespace mantis::clock
