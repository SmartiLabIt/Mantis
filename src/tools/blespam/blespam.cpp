// Mantis - tool "blespam": BLE advertisement spam detector. See blespam.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "blespam.h"

#include <Arduino.h>

#include <cstdio>

#include "core/tool.h"
#include "hal/hal.h"
#include "tools/blescan/blescan.h"

namespace mantis {

namespace blespam {

namespace {

const Kind kKinds[] = {Kind::Apple, Kind::Microsoft, Kind::Samsung, Kind::Google};
constexpr int kKindCount = sizeof(kKinds) / sizeof(kKinds[0]);
int g_count[kKindCount] = {};

int indexOf(Kind k) {
    for (int i = 0; i < kKindCount; ++i) {
        if (kKinds[i] == k) return i;
    }
    return -1;
}

}  // namespace

void start() { blescan::start(); }
void stop() { blescan::stop(); }
bool running() { return blescan::running(); }

int refresh() {
    for (int i = 0; i < kKindCount; ++i) g_count[i] = 0;
    const int n = blescan::count();
    for (int i = 0; i < n; ++i) {
        const blescan::Device& d = blescan::at(i);
        if (!blescan::fresh(d)) continue;
        const Kind k = classify(d.company, d.services, d.serviceCount);
        const int idx = indexOf(k);
        if (idx >= 0) ++g_count[idx];
    }
    int worst = 0;
    for (int i = 0; i < kKindCount; ++i) {
        const int s = severity(level(g_count[i]));
        if (s > worst) worst = s;
    }
    return worst;
}

int kinds() { return kKindCount; }
Kind kindAt(int i) { return (i >= 0 && i < kKindCount) ? kKinds[i] : Kind::None; }
int countFor(Kind k) {
    const int idx = indexOf(k);
    return idx >= 0 ? g_count[idx] : 0;
}
Level levelFor(Kind k) { return level(countFor(k)); }

}  // namespace blespam

// ---- console ----------------------------------------------------------------------------------

namespace {

void printReport(Output& out) {
    const int worst = blespam::refresh();
    out.printf("  %s\r\n", worst >= 2   ? "BLE SPAM FLOOD"
                           : worst == 1 ? "possible BLE spam"
                                        : "no BLE spam");
    if (!blespam::running()) out.println("  scanner stopped: 'blespam start'");
    for (int i = 0; i < blespam::kinds(); ++i) {
        const blespam::Kind k = blespam::kindAt(i);
        out.printf("  %-22s %3d advertisers  %s\r\n", blespam::kindName(k), blespam::countFor(k),
                   blespam::levelName(blespam::levelFor(k)));
    }
}

void cmdBlespam(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2) {
        if (equalsIgnoreCase(argv[1], "start")) {
            blespam::start();
            out.println("  watching: the BLE scanner is running, 'blespam' shows the counts");
            return;
        }
        if (equalsIgnoreCase(argv[1], "stop")) {
            blespam::stop();
            out.println("  stopped");
            return;
        }
        out.println("usage: blespam [start | stop]   (no argument: show the counts now)");
        return;
    }
    printReport(out);
}

class BleSpamTool : public Tool {
public:
    const char* id() const override { return "blespam"; }
    const char* title() const override { return "BLE spam detector"; }
    ToolCategory category() const override { return ToolCategory::Bluetooth; }
    uint32_t requiredCaps() const override { return hal::CapBle; }

    void begin(CommandTable& commands) override {
        commands.add({"blespam", "[start | stop]", "Detect Bluetooth LE advertisement spam floods", cmdBlespam,
                      this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::BleSpamTool;
MANTIS_TOOL(BleSpamTool)
