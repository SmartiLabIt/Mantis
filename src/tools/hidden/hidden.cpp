// Mantis - tool "hidden": hidden-SSID revealer. See hidden.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "hidden.h"

#include <Arduino.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "hal/hal.h"

namespace mantis {

namespace hidden {

namespace {

constexpr uint8_t kChannels[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
#if CONFIG_SOC_WIFI_SUPPORT_5G
    36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144,
    149, 153, 157, 161, 165,
#endif
};
constexpr int kChannelCount = sizeof(kChannels) / sizeof(kChannels[0]);
constexpr uint32_t kDwellMs = 1500;  // naming frames are occasional: dwell long, or lock a channel

struct RawMgmt {
    uint8_t channel;
    uint16_t len;
    uint8_t bytes[128];  // the SSID element is well within the first bytes of these frames
};
QueueHandle_t g_queue = nullptr;
std::atomic<uint8_t> g_channelNow {1};
std::atomic<uint32_t> g_drops {0};

Networks g_net;
bool g_running = false;
bool g_hopping = true;
int g_index = 0;
uint32_t g_dwellStart = 0;

void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
    if (type != WIFI_PKT_MGMT) return;
    const auto* p = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    uint16_t len = p->rx_ctrl.sig_len;
    if (len < 24) return;
    const uint8_t* f = p->payload;
    const uint8_t subtype = static_cast<uint8_t>(f[0] >> 4);
    // Beacon (8), probe response (5), association (0) and reassociation (2) request only.
    if (subtype != 8 && subtype != 5 && subtype != 0 && subtype != 2) return;
    if (len > 4) len -= 4;  // drop the FCS

    RawMgmt m;
    uint16_t n = len > sizeof(m.bytes) ? static_cast<uint16_t>(sizeof(m.bytes)) : len;
    memcpy(m.bytes, f, n);
    m.len = n;
    m.channel = g_channelNow.load(std::memory_order_relaxed);
    if (g_queue != nullptr && xQueueSend(g_queue, &m, 0) != pdTRUE) {
        g_drops.fetch_add(1, std::memory_order_relaxed);
    }
}

void tune(int idx) {
    g_index = idx;
    g_channelNow.store(kChannels[idx], std::memory_order_relaxed);
    esp_wifi_set_channel(kChannels[idx], WIFI_SECOND_CHAN_NONE);
    g_dwellStart = millis();
}

int channelIndex(uint8_t ch) {
    for (int i = 0; i < kChannelCount; ++i) {
        if (kChannels[i] == ch) return i;
    }
    return -1;
}

void begin() {
    wifiradio::claim(&stop);
    if (g_queue == nullptr) g_queue = xQueueCreate(24, sizeof(RawMgmt));
    g_drops = 0;
    wifi_promiscuous_filter_t filter {};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;
    esp_wifi_set_promiscuous_filter(&filter);
    esp_wifi_set_promiscuous_rx_cb(&onFrame);
    esp_wifi_set_promiscuous(true);
    g_running = true;
    tune(g_index);
    MLOGI("hidden", "listening, %s", g_hopping ? "hopping" : "on one channel");
}

}  // namespace

void start() {
    g_hopping = true;
    if (g_running) return;
    begin();
}

void startOn(uint8_t ch) {
    const int idx = channelIndex(ch);
    if (idx < 0) return;
    g_hopping = false;
    g_index = idx;
    if (g_running) tune(idx);
    else begin();
}

void stop() {
    if (!g_running) return;
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_promiscuous_rx_cb(nullptr);
    g_running = false;
    wifiradio::release(&stop);
    MLOGI("hidden", "stopped: %d hidden, %d revealed", g_net.count(), g_net.revealedCount());
}

bool running() { return g_running; }
bool hopping() { return g_hopping; }
uint8_t channel() { return g_channelNow.load(); }

void poll() {
    if (g_queue != nullptr) {
        RawMgmt m;
        for (int i = 0; i < 16 && xQueueReceive(g_queue, &m, 0) == pdTRUE; ++i) {
            const MgmtInfo info = parse(m.bytes, m.len);
            if (!info.valid) continue;
            if (info.subtype == 8) {
                if (info.ssid[0] == '\0') g_net.seeHidden(info.bssid, m.channel);
            } else if (info.ssid[0] != '\0') {
                const int idx = g_net.reveal(info.bssid, info.ssid);
                if (idx >= 0) {
                    MLOGI("hidden", "revealed \"%s\" = %02X:%02X:%02X:%02X:%02X:%02X", info.ssid, info.bssid[0],
                          info.bssid[1], info.bssid[2], info.bssid[3], info.bssid[4], info.bssid[5]);
                }
            }
        }
    }
    if (!g_running) return;
    if (g_hopping && millis() - g_dwellStart >= kDwellMs) tune((g_index + 1) % kChannelCount);
}

void clear() { g_net.reset(); }
void ingest(const uint8_t bssid[6], uint8_t channel, const char* ssid, bool revealed) {
    g_net.seeHidden(bssid, channel);
    if (revealed && ssid != nullptr && ssid[0] != '\0') g_net.reveal(bssid, ssid);
}
int count() { return g_net.count(); }
int revealedCount() { return g_net.revealedCount(); }
const Networks::Ap& at(int i) { return g_net.at(i); }

}  // namespace hidden

// ---- console ----------------------------------------------------------------------------------

namespace {

void printList(Output& out) {
    const int n = hidden::count();
    out.printf("  %d hidden access point%s, %d revealed\r\n", n, n == 1 ? "" : "s", hidden::revealedCount());
    for (int i = 0; i < n; ++i) {
        const hidden::Networks::Ap& a = hidden::at(i);
        out.printf("  %02X:%02X:%02X:%02X:%02X:%02X  ch %-3u  %s\r\n", a.bssid[0], a.bssid[1], a.bssid[2], a.bssid[3],
                   a.bssid[4], a.bssid[5], a.channel, a.revealed ? a.ssid : "(not revealed yet)");
    }
}

void cmdHidden(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2) {
        if (equalsIgnoreCase(argv[1], "start")) {
            if (argc > 2) {
                const uint8_t ch = static_cast<uint8_t>(atoi(argv[2]));
                hidden::startOn(ch);
                if (!hidden::running() || hidden::channel() != ch) {
                    out.println("  not a channel of this board");
                    return;
                }
            } else {
                hidden::start();
            }
            out.println("  listening. A hidden name shows when a device probes or joins it.");
            printList(out);
            return;
        }
        if (equalsIgnoreCase(argv[1], "stop")) {
            hidden::stop();
            out.println("  stopped");
            return;
        }
        if (equalsIgnoreCase(argv[1], "clear")) {
            hidden::clear();
            out.println("  cleared");
            return;
        }
        out.println("usage: hidden [start [channel] | stop | clear]");
        return;
    }
    printList(out);
}

class HiddenTool : public Tool {
public:
    const char* id() const override { return "hidden"; }
    const char* title() const override { return "Hidden SSIDs"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        commands.add({"hidden", "[start [channel] | stop | clear]",
                      "Reveal the names of hidden Wi-Fi networks (receive only)", cmdHidden, this});
    }
    void loop() override { hidden::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::HiddenTool;
MANTIS_TOOL(HiddenTool)
