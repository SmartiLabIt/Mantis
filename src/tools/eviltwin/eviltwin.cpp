// Mantis - tool "eviltwin": evil-twin detector. See eviltwin.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "eviltwin.h"

#include <cstdio>
#include <cstring>

#include "core/psram.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "tools/wifiscan/wifiscan.h"

namespace mantis {

namespace eviltwin {

namespace {

constexpr int kMaxFindings = 16;
PsramArray<Ap, wifiscan::kMaxNetworks> g_aps;  // in PSRAM (core/psram.h)
Finding g_findings[kMaxFindings];
int g_count = 0;

}  // namespace

void start() { wifiscan::start(); }
void stop() { wifiscan::stop(); }
bool running() { return wifiscan::running(); }

int refresh() {
    const int n = wifiscan::count();
    int m = 0;
    for (int i = 0; i < n && m < wifiscan::kMaxNetworks; ++i) {
        const wifiscan::Network& net = wifiscan::at(i);
        Ap& a = g_aps[m++];
        memcpy(a.bssid, net.bssid, 6);
        strncpy(a.ssid, net.ssid, sizeof(a.ssid) - 1);
        a.ssid[sizeof(a.ssid) - 1] = '\0';
        a.auth = net.auth;
        a.channel = net.channel;
        a.rssi = net.rssi;
        a.wps = net.wps;
    }
    g_count = analyze(g_aps.data(), m, g_findings, kMaxFindings);
    return g_count;
}

int findingCount() { return g_count; }
const Finding& finding(int i) { return g_findings[i]; }

}  // namespace eviltwin

// ---- console ----------------------------------------------------------------------------------

namespace {

void macText(const uint8_t* m, char* buf, size_t size) {
    snprintf(buf, size, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

const char* severityTag(eviltwin::Reason r) {
    switch (eviltwin::severity(r)) {
        case 2: return "[!!]";
        case 1: return "[! ]";
        default: return "[ i]";
    }
}

void printFindings(Output& out) {
    const int n = eviltwin::refresh();
    out.printf("  %d network%s share a name with a mismatch\r\n", n, n == 1 ? "" : "s");
    if (eviltwin::running()) out.println("  (watching: the Wi-Fi scanner is running)");
    else if (wifiscan::count() == 0) out.println("  run 'wifi scan' first, or 'eviltwin start'");
    char ap1[18], ap2[18];
    for (int i = 0; i < n; ++i) {
        const eviltwin::Finding& f = eviltwin::finding(i);
        macText(f.suspectBssid, ap1, sizeof(ap1));
        macText(f.genuineBssid, ap2, sizeof(ap2));
        out.printf("  %s \"%s\"  (%u APs): %s\r\n", severityTag(f.reason), f.ssid, f.count,
                   eviltwin::reasonText(f.reason));
        out.printf("        suspect %s  %s  ch %u  %d dBm\r\n", ap1, wifiscan::authName(f.suspectAuth),
                   f.suspectChannel, f.suspectRssi);
        out.printf("        other   %s  %s  ch %u\r\n", ap2, wifiscan::authName(f.genuineAuth), f.genuineChannel);
    }
}

void cmdEvilTwin(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2) {
        if (equalsIgnoreCase(argv[1], "start")) {
            eviltwin::start();
            out.println("  watching: the scanner is running, 'eviltwin' shows the findings");
            return;
        }
        if (equalsIgnoreCase(argv[1], "stop")) {
            eviltwin::stop();
            out.println("  stopped");
            return;
        }
        out.println("usage: eviltwin [start | stop]   (no argument: show the findings now)");
        return;
    }
    printFindings(out);
}

class EvilTwinTool : public Tool {
public:
    const char* id() const override { return "eviltwin"; }
    const char* title() const override { return "Evil-twin detector"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        eviltwin::g_aps.data();  // the table in PSRAM, before any other task can touch it
        commands.add({"eviltwin", "[start | stop]", "Find access points that impersonate a network by its name",
                      cmdEvilTwin, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::EvilTwinTool;
MANTIS_TOOL(EvilTwinTool)
