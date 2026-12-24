// Mantis - tool "beacon": iBeacon / Eddystone decoder. See beacon.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "beacon.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/psram.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "tools/blescan/blescan.h"

namespace mantis {

namespace beacon {

namespace {

constexpr int kMax = 24;
PsramArray<Sighting, kMax> g_list;  // in PSRAM (core/psram.h)
int g_count = 0;

void onRaw(const uint8_t* addr, uint8_t, int8_t rssi, const uint8_t* data, uint8_t len) {
    const Beacon b = decode(data, len);
    if (b.type == Type::None) return;
    const uint32_t now = millis();
    int idx = -1;
    for (int i = 0; i < g_count; ++i) {
        if (memcmp(g_list[i].addr, addr, 6) == 0) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        if (g_count >= kMax) {
            // Replace the one not heard for the longest time.
            idx = 0;
            for (int i = 1; i < g_count; ++i) {
                if (g_list[i].lastSeenMs < g_list[idx].lastSeenMs) idx = i;
            }
        } else {
            idx = g_count++;
        }
        memcpy(g_list[idx].addr, addr, 6);
    }
    g_list[idx].rssi = rssi;
    g_list[idx].beacon = b;
    g_list[idx].lastSeenMs = now;
}

}  // namespace

void start() {
    blescan::start();
    blescan::setRawObserver(&onRaw);
}

void stop() {
    blescan::setRawObserver(nullptr);
    blescan::stop();
}

bool running() { return blescan::running(); }

void clear() { g_count = 0; }
int count() { return g_count; }
const Sighting& at(int i) { return g_list[i]; }

}  // namespace beacon

// ---- console ----------------------------------------------------------------------------------

namespace {

void uuidText(const uint8_t* u, char* buf, size_t size) {
    snprintf(buf, size, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", u[0], u[1], u[2],
             u[3], u[4], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
}

void summary(const beacon::Beacon& b, char* buf, size_t size) {
    switch (b.type) {
        case beacon::Type::IBeacon: {
            char u[40];
            uuidText(b.uuid, u, sizeof(u));
            snprintf(buf, size, "iBeacon %s  %u/%u", u, b.major, b.minor);
            break;
        }
        case beacon::Type::EddystoneURL:
            snprintf(buf, size, "URL %s", b.url);
            break;
        case beacon::Type::EddystoneUID:
            snprintf(buf, size, "UID %02x%02x..%02x%02x / %02x%02x%02x%02x%02x%02x", b.nid[0], b.nid[1], b.nid[8],
                     b.nid[9], b.bid[0], b.bid[1], b.bid[2], b.bid[3], b.bid[4], b.bid[5]);
            break;
        case beacon::Type::EddystoneTLM:
            snprintf(buf, size, "Eddystone TLM (telemetry)");
            break;
        case beacon::Type::None:
            buf[0] = '\0';
            break;
    }
}

void cmdBeacon(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2) {
        if (equalsIgnoreCase(argv[1], "start")) {
            beacon::start();
            out.println("  watching: the BLE scanner is running, 'beacon' lists what it decoded");
            return;
        }
        if (equalsIgnoreCase(argv[1], "stop")) {
            beacon::stop();
            out.println("  stopped");
            return;
        }
        if (equalsIgnoreCase(argv[1], "clear")) {
            beacon::clear();
            out.println("  cleared");
            return;
        }
        out.println("usage: beacon [start | stop | clear]   (no argument: list the beacons)");
        return;
    }
    const int n = beacon::count();
    out.printf("  %d beacon%s\r\n", n, n == 1 ? "" : "s");
    char addr[18], text[96];
    for (int i = 0; i < n; ++i) {
        const beacon::Sighting& s = beacon::at(i);
        snprintf(addr, sizeof(addr), "%02X:%02X:%02X:%02X:%02X:%02X", s.addr[0], s.addr[1], s.addr[2], s.addr[3],
                 s.addr[4], s.addr[5]);
        summary(s.beacon, text, sizeof(text));
        out.printf("  %s  %d dBm  %s\r\n", addr, s.rssi, text);
    }
}

class BeaconTool : public Tool {
public:
    const char* id() const override { return "beacon"; }
    const char* title() const override { return "Beacons"; }
    ToolCategory category() const override { return ToolCategory::Bluetooth; }
    uint32_t requiredCaps() const override { return hal::CapBle; }

    void begin(CommandTable& commands) override {
        beacon::g_list.data();  // the table in PSRAM, before any other task can touch it
        commands.add({"beacon", "[start | stop | clear]", "Decode iBeacon and Eddystone beacons nearby", cmdBeacon,
                      this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::BeaconTool;
MANTIS_TOOL(BeaconTool)
