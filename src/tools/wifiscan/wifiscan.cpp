// Mantis - tool "wifiscan": Wi-Fi scanner, passive.
// Command: wifi. Guide: docs/tools/wifiscan.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "wifiscan.h"

#include <Arduino.h>
#include <SD.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/psram.h"
#include "core/clock.h"
#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "hal/hal.h"

namespace mantis {

namespace wifiscan {

namespace {

constexpr uint32_t kGapMs = 100;     // pause between two passes

uint32_t g_dwellMs = kDefaultDwellMs;

PsramArray<Network, kMaxNetworks> g_nets;  // in PSRAM (core/psram.h)
// The display order, in PSRAM with the table (core/psram.h).
PsramArray<int, kMaxNetworks> g_order;
int g_count = 0;
bool g_running = false;
uint32_t g_passes = 0;
uint32_t g_lastStart = 0;

void sortNetworks() {
    for (int i = 0; i < g_count; ++i) g_order[i] = i;
    const uint32_t now = millis();
    auto before = [now](const Network& a, const Network& b) {
        const bool fa = now - a.lastSeen < kFreshMs;
        const bool fb = now - b.lastSeen < kFreshMs;
        if (fa != fb) return fa;
        return a.rssi > b.rssi;
    };
    for (int i = 1; i < g_count; ++i) {  // insertion sort: at most kMaxNetworks entries
        const int v = g_order[i];
        int j = i - 1;
        while (j >= 0 && before(g_nets[v], g_nets[g_order[j]])) {
            g_order[j + 1] = g_order[j];
            --j;
        }
        g_order[j + 1] = v;
    }
}

Network* slotFor(const uint8_t* bssid) {
    for (int i = 0; i < g_count; ++i) {
        if (memcmp(g_nets[i].bssid, bssid, 6) == 0) return &g_nets[i];
    }
    if (g_count < kMaxNetworks) {
        Network* n = &g_nets[g_count++];
        memset(n, 0, sizeof(*n));
        return n;
    }
    // Table full: reuse the network not heard for the longest time.
    Network* oldest = &g_nets[0];
    for (int i = 1; i < g_count; ++i) {
        if (g_nets[i].lastSeen < oldest->lastSeen) oldest = &g_nets[i];
    }
    memset(oldest, 0, sizeof(*oldest));
    return oldest;
}

void merge(int found) {
    const uint32_t now = millis();
    for (int i = 0; i < found; ++i) {
        const auto* ap = static_cast<const wifi_ap_record_t*>(WiFi.getScanInfoByIndex(i));
        if (ap == nullptr) continue;
        Network* n = slotFor(ap->bssid);
        const bool isNew = n->heard == 0;
        memcpy(n->bssid, ap->bssid, 6);
        memcpy(n->ssid, ap->ssid, sizeof(n->ssid) - 1);
        n->ssid[sizeof(n->ssid) - 1] = '\0';
        n->channel = ap->primary;
        n->rssi = ap->rssi;
        if (isNew || ap->rssi > n->bestRssi) n->bestRssi = ap->rssi;
        n->auth = static_cast<uint8_t>(ap->authmode);
        n->phy = static_cast<uint8_t>((ap->phy_11b ? PhyB : 0) | (ap->phy_11g ? PhyG : 0) |
                                      (ap->phy_11n ? PhyN : 0) | (ap->phy_11a ? PhyA : 0) |
                                      (ap->phy_11ac ? PhyAc : 0) | (ap->phy_11ax ? PhyAx : 0));
        if (ap->wps) n->wps = true;  // latch: the WPS IE rides a probe response that may land on any pass
        if (isNew) n->firstSeen = now;
        n->lastSeen = now;
        if (n->heard < UINT16_MAX) ++n->heard;
    }
    sortNetworks();
}

// "+12s" since start, or the local time when it is known.
void formatSeen(uint32_t ms, char* buf, size_t size) {
    struct tm t;
    if (clock::local(t)) {
        const time_t at = time(nullptr) - static_cast<time_t>((millis() - ms) / 1000);
        localtime_r(&at, &t);
        strftime(buf, size, "%Y-%m-%d %H:%M:%S", &t);
    } else {
        snprintf(buf, size, "+%lus", static_cast<unsigned long>(ms / 1000));
    }
}

}  // namespace

void start() {
    if (g_running) return;
    wifiradio::claim(&stop);  // stops the monitor if it had the radio
    g_running = true;
    g_lastStart = 0;
    MLOGI("wifi", "scanner started");
}

void stop() {
    if (!g_running) return;
    g_running = false;
    esp_wifi_scan_stop();
    WiFi.scanDelete();
    wifiradio::release(&stop);
    MLOGI("wifi", "scanner stopped: %d networks", g_count);
}

bool running() { return g_running; }

void poll() {
    if (!g_running) return;
    const int16_t r = WiFi.scanComplete();
    if (r == WIFI_SCAN_RUNNING) return;
    if (r >= 0) {
        merge(r);
        WiFi.scanDelete();
        ++g_passes;
    }
    const uint32_t now = millis();
    if (g_lastStart != 0 && now - g_lastStart < kGapMs) return;
    g_lastStart = now == 0 ? 1 : now;
    // async scan, include hidden networks, active (passive=false), time per channel.
    // Active sends probe requests: the WPS IE is often only in probe responses, so a passive scan
    // leaves WPS undetected. ap->wps is populated from the probe responses an active scan collects.
    WiFi.scanNetworks(true, true, false, g_dwellMs);
}

void setDwell(uint32_t ms) { g_dwellMs = ms < 50 ? 50 : ms > 1500 ? 1500 : ms; }
uint32_t dwell() { return g_dwellMs; }

void clear() {
    g_count = 0;
    g_passes = 0;
}

void ingest(const uint8_t bssid[6], const char* ssid, uint8_t channel, int8_t rssi, uint8_t auth,
            uint8_t phy, bool wps) {
    const uint32_t now = millis();
    Network* n = slotFor(bssid);
    const bool isNew = n->heard == 0;
    memcpy(n->bssid, bssid, 6);
    strlcpy(n->ssid, ssid ? ssid : "", sizeof(n->ssid));
    n->channel = channel;
    n->rssi = rssi;
    if (isNew || rssi > n->bestRssi) n->bestRssi = rssi;
    n->auth = auth;
    n->phy = phy;
    n->wps = wps;
    if (isNew) n->firstSeen = now;
    n->lastSeen = now;
    if (n->heard < UINT16_MAX) ++n->heard;
    sortNetworks();
}

int count() { return g_count; }
const Network& at(int index) { return g_nets[g_order[index]]; }

bool find(const uint8_t* bssid, Network& out) {
    for (int i = 0; i < g_count; ++i) {
        if (memcmp(g_nets[i].bssid, bssid, 6) == 0) {
            out = g_nets[i];
            return true;
        }
    }
    return false;
}
bool fresh(const Network& n) { return millis() - n.lastSeen < kFreshMs; }
uint32_t passes() { return g_passes; }

const char* authName(uint8_t auth) {
    switch (static_cast<wifi_auth_mode_t>(auth)) {
        case WIFI_AUTH_OPEN: return "Open";
        case WIFI_AUTH_WEP: return "WEP";
        case WIFI_AUTH_WPA_PSK: return "WPA";
        case WIFI_AUTH_WPA2_PSK: return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
        case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Ent";
        case WIFI_AUTH_WPA3_PSK: return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
        case WIFI_AUTH_WAPI_PSK: return "WAPI";
        case WIFI_AUTH_OWE: return "OWE";
        case WIFI_AUTH_WPA3_ENT_192: return "WPA3-Ent192";
        case WIFI_AUTH_WPA3_ENTERPRISE: return "WPA3-Ent";
        case WIFI_AUTH_WPA2_WPA3_ENTERPRISE: return "WPA2/3-Ent";
        case WIFI_AUTH_WPA_ENTERPRISE: return "WPA-Ent";
        default: return "?";
    }
}

void phyText(uint8_t phy, char* buf, size_t size) {
    static const struct {
        uint8_t bit;
        const char* name;
    } kNames[] = {{PhyB, "b"}, {PhyG, "g"}, {PhyN, "n"}, {PhyA, "a"}, {PhyAc, "ac"}, {PhyAx, "ax"}};
    size_t used = 0;
    buf[0] = '\0';
    for (const auto& k : kNames) {
        if ((phy & k.bit) == 0) continue;
        const int w = snprintf(buf + used, size - used, "%s%s", used ? "/" : "802.11", k.name);
        if (w < 0 || used + static_cast<size_t>(w) >= size) break;
        used += static_cast<size_t>(w);
    }
}

const char* band(uint8_t channel) { return channel > 14 ? "5 GHz" : "2.4 GHz"; }

bool save(char* path, size_t size) {
    if (!files::newPath("wifi", "csv", path, size)) return false;
    File f = SD.open(path, FILE_WRITE);
    if (!f) return false;
    f.print("bssid,ssid,channel,band,rssi_last,rssi_best,security,standards,wps,first_seen,last_seen,heard\n");
    char phy[32], first[24], last[24];
    for (int i = 0; i < g_count; ++i) {
        const Network& n = at(i);
        phyText(n.phy, phy, sizeof(phy));
        formatSeen(n.firstSeen, first, sizeof(first));
        formatSeen(n.lastSeen, last, sizeof(last));
        f.printf("%02X:%02X:%02X:%02X:%02X:%02X,\"", n.bssid[0], n.bssid[1], n.bssid[2], n.bssid[3],
                 n.bssid[4], n.bssid[5]);
        for (const char* c = n.ssid; *c; ++c) {
            if (*c == '"') f.print('"');  // CSV: a quote is written twice
            f.print(*c);
        }
        f.printf("\",%u,%s,%d,%d,%s,%s,%s,%s,%s,%u\n", n.channel, band(n.channel), n.rssi, n.bestRssi,
                 authName(n.auth), phy, n.wps ? "yes" : "no", first, last, n.heard);
    }
    f.close();
    MLOGI("wifi", "%d networks saved to %s", g_count, path);
    return true;
}

}  // namespace wifiscan

namespace {

void printTable(Output& out) {
    out.printf("  %s, %lu passes, %d networks\r\n", wifiscan::running() ? "scanning" : "stopped",
               static_cast<unsigned long>(wifiscan::passes()), wifiscan::count());
    if (wifiscan::count() == 0) return;
    out.println("   #  dBm   ch  security     BSSID              SSID");
    for (int i = 0; i < wifiscan::count(); ++i) {
        const wifiscan::Network& n = wifiscan::at(i);
        out.printf("  %2d  %4d  %3u  %-11s  %02X:%02X:%02X:%02X:%02X:%02X  %s%s\r\n", i + 1, n.rssi, n.channel,
                   wifiscan::authName(n.auth), n.bssid[0], n.bssid[1], n.bssid[2], n.bssid[3], n.bssid[4],
                   n.bssid[5], n.ssid[0] ? n.ssid : "(hidden)", wifiscan::fresh(n) ? "" : "  [gone]");
    }
}

void cmdWifi(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printTable(out);
        return;
    }
    const char* sub = argv[1];
    if (equalsIgnoreCase(sub, "start")) {
        wifiscan::start();
        out.println("  scanning: 'wifi' shows the networks, 'wifi stop' stops");
    } else if (equalsIgnoreCase(sub, "stop")) {
        wifiscan::stop();
        printTable(out);
    } else if (equalsIgnoreCase(sub, "scan")) {
        const bool wasRunning = wifiscan::running();
        wifiscan::start();
        const uint32_t target = wifiscan::passes() + 1;
        const uint32_t t0 = millis();
        while (wifiscan::passes() < target && millis() - t0 < 15000) {
            wifiscan::poll();
            delay(20);
        }
        if (!wasRunning) wifiscan::stop();
        printTable(out);
    } else if (equalsIgnoreCase(sub, "save")) {
        char path[64];
        if (wifiscan::save(path, sizeof(path))) {
            out.printf("  saved %d networks to %s\r\n", wifiscan::count(), path);
        } else {
            out.println("  not saved: no SD card mounted, or it is full");
        }
    } else if (equalsIgnoreCase(sub, "clear")) {
        wifiscan::clear();
        out.println("  table cleared");
    } else if (equalsIgnoreCase(sub, "dwell")) {
        if (argc > 2) wifiscan::setDwell(static_cast<uint32_t>(atoi(argv[2])));
        out.printf("  listening %lu ms per channel\r\n", static_cast<unsigned long>(wifiscan::dwell()));
    } else {
        out.println("usage: wifi [scan | start | stop | save | clear | dwell [ms]]");
    }
}

class WifiScanTool : public Tool {
public:
    const char* id() const override { return "wifiscan"; }
    const char* title() const override { return "Wi-Fi scanner"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        wifiscan::g_nets.data();  // the table in PSRAM, before any other task can touch it
        commands.add({"wifi", "[scan | start | stop | save | clear | dwell [ms]]",
                      "Wi-Fi networks around (passive scan)", cmdWifi, this});
    }
    void loop() override { wifiscan::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::WifiScanTool;
MANTIS_TOOL(WifiScanTool)
