// Mantis - tool "flipper": Flipper Zero detector. See flipper.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "flipper.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/tool.h"
#include "hal/hal.h"
#include "tools/blescan/blescan.h"

namespace mantis {

namespace flipper {

namespace {

constexpr int kMax = 16;
Unit g_units[kMax];
int g_count = 0;

}  // namespace

void start() { blescan::start(); }
void stop() { blescan::stop(); }
bool running() { return blescan::running(); }

int refresh() {
    const int n = blescan::count();
    g_count = 0;
    for (int i = 0; i < n && g_count < kMax; ++i) {
        const blescan::Device& d = blescan::at(i);
        if (!blescan::fresh(d)) continue;  // only what is in range now
        char name[24];
        if (!match(d.name, name, sizeof(name))) continue;
        Unit& u = g_units[g_count++];
        memcpy(u.addr, d.addr, 6);
        u.addrType = d.addrType;
        strncpy(u.name, name, sizeof(u.name) - 1);
        u.name[sizeof(u.name) - 1] = '\0';
        u.rssi = d.rssi;
        u.presentMs = d.lastSeen >= d.firstSeen ? d.lastSeen - d.firstSeen : 0;
        u.heard = d.heard;
    }
    // Strongest signal first: closest is most useful.
    for (int i = 1; i < g_count; ++i) {
        Unit key = g_units[i];
        int j = i - 1;
        while (j >= 0 && g_units[j].rssi < key.rssi) {
            g_units[j + 1] = g_units[j];
            --j;
        }
        g_units[j + 1] = key;
    }
    return g_count;
}

int count() { return g_count; }
const Unit& unit(int i) { return g_units[i]; }

}  // namespace flipper

// ---- console ----------------------------------------------------------------------------------

namespace {

void addrText(const uint8_t* a, char* buf, size_t size) {
    snprintf(buf, size, "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
}

void printList(Output& out) {
    const int n = flipper::refresh();
    out.printf("  %d Flipper Zero%s nearby\r\n", n, n == 1 ? "" : "s");
    if (!flipper::running()) out.println("  scanner stopped: 'flipper start'");
    char addr[18];
    for (int i = 0; i < n; ++i) {
        const flipper::Unit& u = flipper::unit(i);
        addrText(u.addr, addr, sizeof(addr));
        out.printf("  \"Flipper %s\"  %s  %d dBm  %ds here\r\n", u.name, addr, u.rssi,
                   static_cast<int>(u.presentMs / 1000));
    }
}

void cmdFlipper(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2) {
        if (equalsIgnoreCase(argv[1], "start")) {
            flipper::start();
            out.println("  watching: the BLE scanner is running, 'flipper' shows the findings");
            return;
        }
        if (equalsIgnoreCase(argv[1], "stop")) {
            flipper::stop();
            out.println("  stopped");
            return;
        }
        out.println("usage: flipper [start | stop]   (no argument: show the Flippers now)");
        return;
    }
    printList(out);
}

class FlipperTool : public Tool {
public:
    const char* id() const override { return "flipper"; }
    const char* title() const override { return "Flipper detector"; }
    ToolCategory category() const override { return ToolCategory::Bluetooth; }
    uint32_t requiredCaps() const override { return hal::CapBle; }

    void begin(CommandTable& commands) override {
        commands.add({"flipper", "[start | stop]", "Detect Flipper Zero devices over Bluetooth LE", cmdFlipper,
                      this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::FlipperTool;
MANTIS_TOOL(FlipperTool)
