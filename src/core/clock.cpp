// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "clock.h"

#include <Arduino.h>
#include <Preferences.h>
#include <sys/time.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "drivers/rtc.h"
#include "hal/hal.h"

namespace mantis::clock {

namespace {

constexpr const char* kPrefs = "mantis";
constexpr const char* kDefaultZone = "UTC0";
constexpr time_t kEarliest = 1735689600;  // 2025-01-01: anything before is "not set"

char g_zone[64] = "UTC0";
Source g_source = Source::None;

void applyZone() {
    setenv("TZ", g_zone, 1);
    tzset();
}

void setSystem(time_t utc) {
    timeval tv {utc, 0};
    settimeofday(&tv, nullptr);
}

}  // namespace

void begin() {
    Preferences p;
    p.begin(kPrefs, false);
    const String z = p.isKey("tz") ? p.getString("tz", kDefaultZone) : String(kDefaultZone);
    p.end();
    strncpy(g_zone, z.c_str(), sizeof(g_zone) - 1);
    g_zone[sizeof(g_zone) - 1] = '\0';
    applyZone();

    if (!hal::has(hal::CapRtc)) return;
    time_t utc = 0;
    if (rtc::read(utc) && utc >= kEarliest) {
        setSystem(utc);
        g_source = Source::Rtc;
        char now[24];
        format(now, sizeof(now));
        MLOGI("clock", "%s from the real-time clock", now);
    } else {
        MLOGW("clock", "the real-time clock has no valid time: set it with 'time set'");
    }
}

bool valid() { return g_source != Source::None && time(nullptr) >= kEarliest; }

Source source() { return valid() ? g_source : Source::None; }

const char* sourceName(Source s) {
    switch (s) {
        case Source::Rtc: return "real-time clock";
        case Source::Manual: return "set by hand";
        default: return "not set";
    }
}

bool setUtc(time_t utc) {
    if (utc < kEarliest) return false;
    setSystem(utc);
    g_source = Source::Manual;
    if (hal::has(hal::CapRtc) && !rtc::write(utc)) {
        MLOGW("clock", "time set, but the real-time clock did not take it");
        return false;
    }
    return true;
}

bool setLocal(int year, int month, int day, int hour, int minute, int second) {
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 ||
        minute > 59 || second < 0 || second > 59) {
        return false;
    }
    struct tm t {};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_sec = second;
    t.tm_isdst = -1;  // let the time zone rules decide
    const time_t utc = mktime(&t);
    if (utc == static_cast<time_t>(-1)) return false;
    return setUtc(utc);
}

bool setZone(const char* posix) {
    if (posix == nullptr || posix[0] == '\0' || strlen(posix) >= sizeof(g_zone)) return false;
    strncpy(g_zone, posix, sizeof(g_zone) - 1);
    g_zone[sizeof(g_zone) - 1] = '\0';
    applyZone();
    Preferences p;
    p.begin(kPrefs, false);
    p.putString("tz", g_zone);
    p.end();
    return true;
}

const char* zone() { return g_zone; }

namespace {

constexpr ZonePreset kPresets[] = {
    {"UTC", "Universal time, no summer time", "UTC0"},
    {"Central Europe", "Italy, Germany, France, Spain", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Western Europe", "UK, Ireland, Portugal", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Eastern Europe", "Greece, Romania, Finland", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"Moscow, Istanbul", "UTC+3, no summer time", "MSK-3"},
    {"India", "UTC+5:30", "IST-5:30"},
    {"China, Singapore", "UTC+8", "CST-8"},
    {"Japan, Korea", "UTC+9", "JST-9"},
    {"Australia East", "Sydney, Melbourne", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"US Eastern", "New York, Miami, Toronto", "EST5EDT,M3.2.0,M11.1.0"},
    {"US Central", "Chicago, Dallas, Mexico City", "CST6CDT,M3.2.0,M11.1.0"},
    {"US Mountain", "Denver, Calgary", "MST7MDT,M3.2.0,M11.1.0"},
    {"US Pacific", "Los Angeles, Seattle, Vancouver", "PST8PDT,M3.2.0,M11.1.0"},
    {"Brazil", "Sao Paulo, UTC-3", "BRT3"},
};

}  // namespace

int zonePresetCount() { return static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0])); }

const ZonePreset& zonePreset(int index) { return kPresets[index]; }

int currentZonePreset() {
    for (int i = 0; i < zonePresetCount(); ++i) {
        if (strcmp(kPresets[i].posix, g_zone) == 0) return i;
    }
    return -1;
}

bool local(struct tm& out) {
    if (!valid()) return false;
    const time_t now = time(nullptr);
    localtime_r(&now, &out);
    return true;
}

void format(char* buf, size_t size) {
    struct tm t;
    if (!local(t)) {
        snprintf(buf, size, "time not set");
        return;
    }
    strftime(buf, size, "%Y-%m-%d %H:%M:%S", &t);
}

void stamp(char* buf, size_t size) {
    struct tm t;
    if (!local(t)) {
        snprintf(buf, size, "boot-%lu", static_cast<unsigned long>(millis() / 1000));
        return;
    }
    strftime(buf, size, "%Y%m%d-%H%M%S", &t);
}

}  // namespace mantis::clock
