// Mantis - tool "locate": find one access point by its signal, receive only.
// Command: locate. Guide: docs/tools/locate.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "locate.h"

#include <Arduino.h>
#include <esp_wifi.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "hal/hal.h"
#include "tools/wifiscan/wifiscan.h"

namespace mantis {

namespace locate {

namespace {

uint8_t g_bssid[6] = {};
char g_ssid[33] = "";
uint8_t g_channel = 0;
bool g_running = false;
bool g_remote = false;              // the C5 holds the radio; samples arrive through ingest()
std::atomic<int> g_lastRaw {0};     // most recent raw RSSI, 0 = none
std::atomic<uint32_t> g_lastHeard {0};
float g_smooth = 0;
bool g_have = false;
int8_t g_best = -128;

void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
    (void)type;
    const auto* p = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    if (p->rx_ctrl.sig_len < 16) return;
    const uint8_t* f = p->payload;
    // Match the target in addr2 (source) or addr3 (BSSID): frames from or about the access point.
    if (memcmp(f + 10, g_bssid, 6) != 0 && memcmp(f + 16, g_bssid, 6) != 0) return;
    g_lastRaw.store(p->rx_ctrl.rssi, std::memory_order_relaxed);
    g_lastHeard.store(millis(), std::memory_order_relaxed);
}

}  // namespace

void start(const uint8_t* bssid, uint8_t channel, const char* ssid) {
    memcpy(g_bssid, bssid, 6);
    g_channel = channel;
    strncpy(g_ssid, ssid, sizeof(g_ssid) - 1);
    g_ssid[sizeof(g_ssid) - 1] = '\0';
    g_have = false;
    g_best = -128;
    g_lastRaw = 0;
    g_lastHeard = 0;
    wifiradio::claim(&stop);
    wifi_promiscuous_filter_t filter {};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA;
    esp_wifi_set_promiscuous_filter(&filter);
    esp_wifi_set_promiscuous_rx_cb(&onFrame);
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
    g_remote = false;
    g_running = true;
    MLOGI("locate", "locating \"%s\" on channel %u", g_ssid, g_channel);
}

void startRemote(const uint8_t* bssid, uint8_t channel, const char* ssid) {
    memcpy(g_bssid, bssid, 6);
    g_channel = channel;
    strncpy(g_ssid, ssid, sizeof(g_ssid) - 1);
    g_ssid[sizeof(g_ssid) - 1] = '\0';
    g_have = false;
    g_best = -128;
    g_lastRaw = 0;
    g_lastHeard = 0;
    g_remote = true;
    g_running = true;
    MLOGI("locate", "locating \"%s\" on channel %u (C5)", g_ssid, g_channel);
}

void ingest(int8_t raw, bool heard) {
    if (!g_running) return;
    g_lastRaw.store(raw, std::memory_order_relaxed);
    if (heard) g_lastHeard.store(millis(), std::memory_order_relaxed);
}

void stop() {
    if (!g_running) return;
    if (!g_remote) {
        esp_wifi_set_promiscuous(false);
        esp_wifi_set_promiscuous_rx_cb(nullptr);
        wifiradio::release(&stop);
    }
    g_running = false;
    g_remote = false;
}

bool running() { return g_running; }

void poll() {
    if (!g_running) return;
    const int raw = g_lastRaw.load(std::memory_order_relaxed);
    if (raw != 0 && millis() - g_lastHeard.load() < 1500) {
        g_smooth = g_have ? g_smooth + (raw - g_smooth) * 0.35f : raw;
        g_have = true;
        if (raw > g_best) g_best = static_cast<int8_t>(raw);
    }
}

int8_t rssi() { return g_have ? static_cast<int8_t>(g_smooth) : 0; }
int8_t best() { return g_best; }
bool heard() { return millis() - g_lastHeard.load() < 1500; }
uint32_t lastHeardMs() { return g_lastHeard.load(); }
const char* ssid() { return g_ssid; }
const uint8_t* bssid() { return g_bssid; }
uint8_t channel() { return g_channel; }

}  // namespace locate

namespace {

void cmdLocate(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        if (locate::running()) {
            out.printf("  locating \"%s\" on channel %u: %d dBm, best %d\r\n", locate::ssid(), locate::channel(),
                       locate::rssi(), locate::best());
            out.println("  'locate stop' to end");
        } else {
            out.println("usage: locate <bssid>   (bssid must be in 'wifi scan')");
            out.println("       locate stop");
        }
        return;
    }
    if (equalsIgnoreCase(argv[1], "stop")) {
        locate::stop();
        out.println("  stopped");
        return;
    }
    unsigned b[6];
    if (sscanf(argv[1], "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) {
        out.println("  give a BSSID, like 04:95:E6:E4:2B:F2");
        return;
    }
    uint8_t bssid[6];
    for (int i = 0; i < 6; ++i) bssid[i] = static_cast<uint8_t>(b[i]);
    wifiscan::Network net;
    if (!wifiscan::find(bssid, net)) {
        out.println("  that BSSID is not in the scan table: run 'wifi scan' first");
        return;
    }
    locate::start(bssid, net.channel, net.ssid);
    out.printf("  locating \"%s\" on channel %u. Walk around; the signal rises as you near it.\r\n", net.ssid,
               net.channel);
}

class LocateTool : public Tool {
public:
    const char* id() const override { return "locate"; }
    const char* title() const override { return "Locate"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        commands.add({"locate", "<bssid> | stop", "Find an access point by its signal (passive)", cmdLocate, this});
    }
    void loop() override { locate::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::LocateTool;
MANTIS_TOOL(LocateTool)
