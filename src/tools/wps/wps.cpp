// Mantis - tool "wps": list the access points that leave WPS on. See wps.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "wps.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/psram.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "tools/wifiscan/wifiscan.h"

namespace mantis {

namespace wps {

namespace {

constexpr int kMax = 32;
PsramArray<Ap, kMax> g_aps;  // in PSRAM (core/psram.h)
int g_count = 0;

}  // namespace

void start() { wifiscan::start(); }
void stop() { wifiscan::stop(); }
bool running() { return wifiscan::running(); }

int refresh() {
    const int n = wifiscan::count();
    g_count = 0;
    for (int i = 0; i < n && g_count < kMax; ++i) {
        const wifiscan::Network& net = wifiscan::at(i);
        if (!net.wps || !wifiscan::fresh(net)) continue;
        Ap& a = g_aps[g_count++];
        memcpy(a.bssid, net.bssid, 6);
        strncpy(a.ssid, net.ssid, sizeof(a.ssid) - 1);
        a.ssid[sizeof(a.ssid) - 1] = '\0';
        a.channel = net.channel;
        a.rssi = net.rssi;
        a.auth = net.auth;
    }
    return g_count;
}

int count() { return g_count; }
const Ap& at(int i) { return g_aps[i]; }

}  // namespace wps

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdWps(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2) {
        if (equalsIgnoreCase(argv[1], "start")) {
            wps::start();
            out.println("  watching: the Wi-Fi scanner is running, 'wps' lists the access points");
            return;
        }
        if (equalsIgnoreCase(argv[1], "stop")) {
            wps::stop();
            out.println("  stopped");
            return;
        }
        out.println("usage: wps [start | stop]   (no argument: list the WPS access points now)");
        return;
    }
    const int n = wps::refresh();
    out.printf("  %d access point%s with WPS on\r\n", n, n == 1 ? "" : "s");
    if (!wps::running() && wifiscan::count() == 0) out.println("  run 'wifi scan' first, or 'wps start'");
    char bssid[18];
    for (int i = 0; i < n; ++i) {
        const wps::Ap& a = wps::at(i);
        snprintf(bssid, sizeof(bssid), "%02X:%02X:%02X:%02X:%02X:%02X", a.bssid[0], a.bssid[1], a.bssid[2], a.bssid[3],
                 a.bssid[4], a.bssid[5]);
        out.printf("  %-18s ch %-3u %-10s %d dBm  %s\r\n", bssid, a.channel, wifiscan::authName(a.auth), a.rssi,
                   a.ssid[0] ? a.ssid : "(hidden)");
    }
}

class WpsTool : public Tool {
public:
    const char* id() const override { return "wps"; }
    const char* title() const override { return "WPS audit"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        wps::g_aps.data();  // the table in PSRAM, before any other task can touch it
        commands.add({"wps", "[start | stop]", "List the access points that leave WPS on (passive)", cmdWps, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::WpsTool;
MANTIS_TOOL(WpsTool)
