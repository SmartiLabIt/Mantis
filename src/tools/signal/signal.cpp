// Mantis - tool "signal": per-AP signal timeline. See signal.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "signal.h"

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

namespace signal {

namespace {

constexpr uint32_t kSampleMs = 250;   // one point every 250 ms: 120 points = 30 s of history
constexpr uint32_t kHeardMs = 1500;   // not heard for this long: a gap in the line

uint8_t g_bssid[6] = {};
char g_ssid[33] = "";
uint8_t g_channel = 0;
bool g_running = false;
bool g_remote = false;  // the C5 holds the radio; samples arrive through ingest()
std::atomic<int> g_lastRaw {0};
std::atomic<uint32_t> g_lastHeard {0};
uint32_t g_lastSample = 0;
Track g_track;

void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
    (void)type;
    const auto* p = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    if (p->rx_ctrl.sig_len < 22) return;
    const uint8_t* f = p->payload;
    // Match the access point in addr2 (source) or addr3 (BSSID).
    if (memcmp(f + 10, g_bssid, 6) != 0 && memcmp(f + 16, g_bssid, 6) != 0) return;
    g_lastRaw.store(p->rx_ctrl.rssi, std::memory_order_relaxed);
    g_lastHeard.store(millis(), std::memory_order_relaxed);
}

}  // namespace

void start(const uint8_t* b, uint8_t channel, const char* ssid) {
    memcpy(g_bssid, b, 6);
    g_channel = channel;
    strncpy(g_ssid, ssid, sizeof(g_ssid) - 1);
    g_ssid[sizeof(g_ssid) - 1] = '\0';
    g_track.reset();
    g_lastRaw = 0;
    g_lastHeard = 0;
    g_lastSample = millis();
    wifiradio::claim(&stop);
    wifi_promiscuous_filter_t filter {};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA;
    esp_wifi_set_promiscuous_filter(&filter);
    esp_wifi_set_promiscuous_rx_cb(&onFrame);
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
    g_remote = false;
    g_running = true;
    MLOGI("signal", "watching \"%s\" on channel %u", g_ssid, g_channel);
}

void startRemote(const uint8_t* b, uint8_t channel, const char* ssid) {
    memcpy(g_bssid, b, 6);
    g_channel = channel;
    strncpy(g_ssid, ssid, sizeof(g_ssid) - 1);
    g_ssid[sizeof(g_ssid) - 1] = '\0';
    g_track.reset();
    g_lastRaw = 0;
    g_lastHeard = 0;
    g_lastSample = millis();
    g_remote = true;
    g_running = true;
    MLOGI("signal", "watching \"%s\" on channel %u (C5)", g_ssid, g_channel);
}

void ingest(int8_t raw, bool heard) {
    if (!g_running) return;
    g_lastRaw.store(raw, std::memory_order_relaxed);
    if (heard) g_lastHeard.store(millis(), std::memory_order_relaxed);
}

int8_t lastRaw() { return static_cast<int8_t>(g_lastRaw.load(std::memory_order_relaxed)); }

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
    const uint32_t now = millis();
    if (now - g_lastSample < kSampleMs) return;
    g_lastSample = now;
    const bool heardNow = now - g_lastHeard.load(std::memory_order_relaxed) < kHeardMs;
    g_track.push(heardNow ? static_cast<int8_t>(g_lastRaw.load(std::memory_order_relaxed)) : 0);
}

bool heard() { return millis() - g_lastHeard.load() < kHeardMs; }
const char* ssid() { return g_ssid; }
const uint8_t* bssid() { return g_bssid; }
uint8_t channel() { return g_channel; }
const Track& track() { return g_track; }

}  // namespace signal

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdSignal(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        if (signal::running()) {
            const signal::Track& t = signal::track();
            out.printf("  \"%s\" ch %u: now %d, min %d, max %d, avg %d (%d samples)\r\n", signal::ssid(),
                       signal::channel(), t.newest(), t.min(), t.max(), t.avg(), t.heardCount());
            out.println("  'signal stop' to end");
        } else {
            out.println("usage: signal <bssid>   (bssid must be in 'wifi scan')");
            out.println("       signal stop");
        }
        return;
    }
    if (equalsIgnoreCase(argv[1], "stop")) {
        signal::stop();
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
    signal::start(bssid, net.channel, net.ssid);
    out.printf("  watching \"%s\" on channel %u\r\n", net.ssid, net.channel);
}

class SignalTool : public Tool {
public:
    const char* id() const override { return "signal"; }
    const char* title() const override { return "Signal"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        commands.add({"signal", "<bssid> | stop", "Watch one access point's signal over time (passive)", cmdSignal,
                      this});
    }
    void loop() override { signal::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::SignalTool;
MANTIS_TOOL(SignalTool)
