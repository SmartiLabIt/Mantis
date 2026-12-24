// Mantis - tool "tracker": Bluetooth tracker shadow monitor. See tracker.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "tracker.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/psram.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "tools/blescan/blescan.h"

namespace mantis {

namespace tracker {

namespace {

constexpr int kMax = 24;
PsramArray<Entry, kMax> g_entries;  // in PSRAM (core/psram.h)
int g_count = 0;
int g_concern = 0;

}  // namespace

void start() { blescan::start(); }
void stop() { blescan::stop(); }
bool running() { return blescan::running(); }

int refresh() {
    const uint32_t now = millis();
    const int n = blescan::count();
    g_count = 0;
    for (int i = 0; i < n && g_count < kMax; ++i) {
        const blescan::Device& d = blescan::at(i);
        if (d.tracker == nullptr) continue;
        Observation o;
        o.firstSeenMs = d.firstSeen;
        o.lastSeenMs = d.lastSeen;
        o.heard = d.heard;
        o.separated = d.separated;
        Entry& e = g_entries[g_count++];
        memcpy(e.addr, d.addr, 6);
        e.addrType = d.addrType;
        strncpy(e.name, d.name, sizeof(e.name) - 1);
        e.name[sizeof(e.name) - 1] = '\0';
        e.family = d.tracker;
        e.separated = d.separated;
        e.rssi = d.rssi;
        e.level = classify(o, now);
        e.presentMs = d.lastSeen >= d.firstSeen ? d.lastSeen - d.firstSeen : 0;
        e.heard = d.heard;
    }
    // Most worrying first: higher level, then stronger signal.
    for (int i = 1; i < g_count; ++i) {
        Entry key = g_entries[i];
        int j = i - 1;
        while (j >= 0 && (severity(g_entries[j].level) < severity(key.level) ||
                          (severity(g_entries[j].level) == severity(key.level) && g_entries[j].rssi < key.rssi))) {
            g_entries[j + 1] = g_entries[j];
            --j;
        }
        g_entries[j + 1] = key;
    }
    g_concern = 0;
    for (int i = 0; i < g_count; ++i) {
        if (isConcern(g_entries[i].level)) ++g_concern;
    }
    return g_count;
}

int count() { return g_count; }
int concernCount() { return g_concern; }
const Entry& entry(int i) { return g_entries[i]; }

}  // namespace tracker

// ---- console ----------------------------------------------------------------------------------

namespace {

void addrText(const uint8_t* a, char* buf, size_t size) {
    snprintf(buf, size, "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
}

const char* levelTag(tracker::Level l) {
    switch (tracker::severity(l)) {
        case 2: return "[!!]";
        case 1: return "[! ]";
        default: return "[ i]";
    }
}

void printList(Output& out) {
    const int n = tracker::refresh();
    out.printf("  %d tracker%s, %d worth a look\r\n", n, n == 1 ? "" : "s", tracker::concernCount());
    if (!tracker::running()) out.println("  scanner stopped: 'tracker start'");
    char addr[18];
    for (int i = 0; i < n; ++i) {
        const tracker::Entry& e = tracker::entry(i);
        addrText(e.addr, addr, sizeof(addr));
        out.printf("  %s %-16s %s  %s%s  %ds here  %d dBm\r\n", levelTag(e.level), e.family, addr,
                   tracker::levelText(e.level), e.separated ? ", away from owner" : "",
                   static_cast<int>(e.presentMs / 1000), e.rssi);
    }
}

void cmdTracker(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2) {
        if (equalsIgnoreCase(argv[1], "start")) {
            tracker::start();
            out.println("  watching: the BLE scanner is running, 'tracker' shows the findings");
            return;
        }
        if (equalsIgnoreCase(argv[1], "stop")) {
            tracker::stop();
            out.println("  stopped");
            return;
        }
        out.println("usage: tracker [start | stop]   (no argument: show the trackers now)");
        return;
    }
    printList(out);
}

class TrackerTool : public Tool {
public:
    const char* id() const override { return "tracker"; }
    const char* title() const override { return "Tracker monitor"; }
    ToolCategory category() const override { return ToolCategory::Bluetooth; }
    uint32_t requiredCaps() const override { return hal::CapBle; }

    void begin(CommandTable& commands) override {
        tracker::g_entries.data();  // the table in PSRAM, before any other task can touch it
        commands.add({"tracker", "[start | stop]",
                      "Watch for Bluetooth trackers that may be travelling with you", cmdTracker, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::TrackerTool;
MANTIS_TOOL(TrackerTool)
