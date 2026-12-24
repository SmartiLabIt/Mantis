// Mantis - tool "loopmax": LoopMaxPro device finder. See loopmax.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "loopmax.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>

#include <cstdio>
#include <cstring>

#include "core/psram.h"
#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "hal/hal.h"
#include "tools/wifiscan/wifiscan.h"

namespace mantis {

namespace loopmax {

namespace {

PsramBox<Devices> g_store;  // in PSRAM (core/psram.h)
char g_ssid[33] = "";
char g_pass[65] = "";
bool g_credsLoaded = false;

constexpr uint32_t kConnectMs = 8000;  // time to join the network
constexpr const char* kPrefsNs = "loopmax";

void loadCreds() {
    if (g_credsLoaded) return;
    Preferences p;
    if (p.begin(kPrefsNs, true)) {
        const String s = p.getString("ssid", "");
        const String w = p.getString("pass", "");
        strncpy(g_ssid, s.c_str(), sizeof(g_ssid) - 1);
        strncpy(g_pass, w.c_str(), sizeof(g_pass) - 1);
        p.end();
    }
    g_credsLoaded = true;
}

// The arbiter's stop hook for our station connection.
void lanStop() { WiFi.disconnect(true, false); }

}  // namespace

void startAp() { wifiscan::start(); }
void stopAp() { wifiscan::stop(); }
bool apRunning() { return wifiscan::running(); }

int refreshAp() {
    const int n = wifiscan::count();
    int found = 0;
    for (int i = 0; i < n; ++i) {
        const wifiscan::Network& net = wifiscan::at(i);
        char suffix[16];
        if (!matchAp(net.ssid, suffix, sizeof(suffix))) continue;
        Device d;
        strncpy(d.key, net.ssid, sizeof(d.key) - 1);
        strncpy(d.name, net.ssid, sizeof(d.name) - 1);
        d.ap = true;
        d.rssi = net.rssi;
        d.channel = net.channel;
        if (g_store->add(d) >= 0) ++found;
    }
    return found;
}

bool hasCreds() {
    loadCreds();
    return g_ssid[0] != '\0';
}
const char* savedSsid() {
    loadCreds();
    return g_ssid;
}

void saveCreds(const char* ssid, const char* pass) {
    strncpy(g_ssid, ssid ? ssid : "", sizeof(g_ssid) - 1);
    g_ssid[sizeof(g_ssid) - 1] = '\0';
    strncpy(g_pass, pass ? pass : "", sizeof(g_pass) - 1);
    g_pass[sizeof(g_pass) - 1] = '\0';
    g_credsLoaded = true;
    Preferences p;
    if (p.begin(kPrefsNs, false)) {
        p.putString("ssid", g_ssid);
        p.putString("pass", g_pass);
        p.end();
    }
}

void forgetCreds() {
    g_ssid[0] = '\0';
    g_pass[0] = '\0';
    g_credsLoaded = true;
    Preferences p;
    if (p.begin(kPrefsNs, false)) {
        p.clear();
        p.end();
    }
}

bool browseLan(const char* ssid, const char* pass, char* status, size_t statusSize) {
    auto say = [&](const char* s) {
        if (status && statusSize) {
            strncpy(status, s, statusSize - 1);
            status[statusSize - 1] = '\0';
        }
    };
    if (ssid == nullptr || ssid[0] == '\0') {
        say("no network set");
        return false;
    }

    wifiradio::claim(&lanStop);  // station mode, radio on; stops the passive scanner
    WiFi.begin(ssid, pass);
    const uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < kConnectMs) delay(100);
    if (WiFi.status() != WL_CONNECTED) {
        WiFi.disconnect(true, false);
        wifiradio::release(&lanStop);
        say("could not join the network");
        MLOGW("loopmax", "join failed: %s", ssid);
        return false;
    }

    MDNS.end();
    MDNS.begin("mantis");
    const int n = MDNS.queryService(kService, "tcp");
    int added = 0;
    for (int i = 0; i < n; ++i) {
        Device d;
        const String host = MDNS.hostname(i);
        const String inst = MDNS.instanceName(i);
        strncpy(d.key, host.length() ? host.c_str() : inst.c_str(), sizeof(d.key) - 1);
        strncpy(d.name, inst.length() ? inst.c_str() : host.c_str(), sizeof(d.name) - 1);
        // TXT keys a LoopMaxPro device announces: "name" (friendly name), "title" (the product,
        // e.g. "MeteoWifi"), "fw" (the firmware version).
        if (MDNS.hasTxt(i, "name")) strncpy(d.name, MDNS.txt(i, "name").c_str(), sizeof(d.name) - 1);
        if (MDNS.hasTxt(i, "title")) strncpy(d.product, MDNS.txt(i, "title").c_str(), sizeof(d.product) - 1);
        if (MDNS.hasTxt(i, "fw")) strncpy(d.version, MDNS.txt(i, "fw").c_str(), sizeof(d.version) - 1);
        const IPAddress ip = MDNS.address(i);
        for (int k = 0; k < 4; ++k) d.ip[k] = ip[k];
        d.lan = true;
        if (d.key[0] != '\0' && g_store->add(d) >= 0) ++added;
    }
    MDNS.end();
    WiFi.disconnect(true, false);
    wifiradio::release(&lanStop);

    char msg[48];
    snprintf(msg, sizeof(msg), "%d device%s on the network", n, n == 1 ? "" : "s");
    say(msg);
    MLOGI("loopmax", "mDNS on %s: %d device(s)", ssid, n);
    return true;
}

bool browseSaved(char* status, size_t statusSize) {
    loadCreds();
    return browseLan(g_ssid, g_pass, status, statusSize);
}

int count() { return g_store->count(); }
const Device& device(int i) { return g_store->at(i); }
void clearDevices() { g_store->reset(); }

}  // namespace loopmax

// ---- console ----------------------------------------------------------------------------------

namespace {

void printList(Output& out) {
    const int n = loopmax::count();
    out.printf("  %d LoopMaxPro device%s\r\n", n, n == 1 ? "" : "s");
    for (int i = 0; i < n; ++i) {
        const loopmax::Device& d = loopmax::device(i);
        char where[40] = "";
        if (d.lan) {
            snprintf(where, sizeof(where), "LAN %u.%u.%u.%u", d.ip[0], d.ip[1], d.ip[2], d.ip[3]);
        } else if (d.ap) {
            snprintf(where, sizeof(where), "AP ch %u %d dBm", d.channel, d.rssi);
        }
        out.printf("  %-24s %-10s %-8s %s\r\n", d.name[0] ? d.name : d.key, d.product[0] ? d.product : "",
                   d.version[0] ? d.version : "", where);
    }
}

void cmdLoopmax(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        if (loopmax::apRunning()) loopmax::refreshAp();
        printList(out);
        out.println("  'loopmax ap' scans for AP-mode devices; 'loopmax net <ssid> <pass>' searches the LAN");
        return;
    }
    const char* sub = argv[1];
    if (equalsIgnoreCase(sub, "ap")) {
        loopmax::startAp();
        loopmax::refreshAp();
        out.println("  passive scan running; run 'loopmax' again to refresh the list");
        printList(out);
    } else if (equalsIgnoreCase(sub, "net") && argc >= 4) {
        loopmax::saveCreds(argv[2], argv[3]);
        out.printf("  network saved (%s); joining and searching...\r\n", argv[2]);
        char status[48];
        loopmax::browseSaved(status, sizeof(status));
        out.printf("  %s\r\n", status);
        printList(out);
    } else if (equalsIgnoreCase(sub, "browse")) {
        if (!loopmax::hasCreds()) {
            out.println("  no network saved: 'loopmax net <ssid> <pass>' first");
            return;
        }
        out.printf("  joining %s and searching...\r\n", loopmax::savedSsid());
        char status[48];
        loopmax::browseSaved(status, sizeof(status));
        out.printf("  %s\r\n", status);
        printList(out);
    } else if (equalsIgnoreCase(sub, "forget")) {
        loopmax::forgetCreds();
        out.println("  saved network cleared");
    } else if (equalsIgnoreCase(sub, "clear")) {
        loopmax::clearDevices();
        out.println("  list cleared");
    } else if (equalsIgnoreCase(sub, "stop")) {
        loopmax::stopAp();
        out.println("  stopped");
    } else {
        out.println("usage: loopmax [ap | net <ssid> <pass> | browse | forget | clear | stop]");
    }
}

class LoopmaxTool : public Tool {
public:
    const char* id() const override { return "loopmax"; }
    const char* title() const override { return "LoopMax finder"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        loopmax::g_store.get();  // in PSRAM, before any other task can touch it
        commands.add({"loopmax", "[ap | net <ssid> <pass> | browse | forget | clear | stop]",
                      "Find SmartiLab LoopMaxPro devices (AP scan, or mDNS on your network)", cmdLoopmax, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::LoopmaxTool;
MANTIS_TOOL(LoopmaxTool)
