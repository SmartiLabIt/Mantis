// Mantis - tool "probes": probe-request logger, receive only.
// Command: probes. Guide: docs/tools/probes.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "probes.h"

#include <Arduino.h>
#include <SD.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>
#include <cstdio>
#include <cstring>

#include "core/psram.h"
#include "core/clock.h"
#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "hal/hal.h"

namespace mantis {

namespace probes {

namespace {

constexpr uint8_t kChannels[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
#if CONFIG_SOC_WIFI_SUPPORT_5G
    36, 40, 44, 48, 149, 153, 157, 161,
#endif
};
constexpr int kChannelCount = sizeof(kChannels) / sizeof(kChannels[0]);
constexpr uint32_t kDwellMs = 300;

struct Obs {
    char ssid[33];
    uint32_t deviceHash;
    int8_t rssi;
    uint8_t channel;
};

PsramArray<Probe, kMaxProbes> g_pr;  // in PSRAM (core/psram.h)
// The display order, in PSRAM with the table (core/psram.h).
PsramArray<int, kMaxProbes> g_order;
int g_count = 0;
bool g_running = false;
std::atomic<uint32_t> g_requests {0};
QueueHandle_t g_queue = nullptr;
std::atomic<int> g_channelIdx {0};
int g_index = 0;
uint32_t g_dwellStart = 0;

uint32_t hash32(const uint8_t* data, int len) {
    uint32_t h = 2166136261u;  // FNV-1a
    for (int i = 0; i < len; ++i) h = (h ^ data[i]) * 16777619u;
    return h;
}

void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
    if (type != WIFI_PKT_MGMT) return;
    const auto* p = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    const uint16_t len = p->rx_ctrl.sig_len;
    if (len < 28) return;
    const uint8_t* f = p->payload;
    if ((f[0] >> 4) != 4) return;  // probe request
    // After the 24-byte header, the first element is the SSID: id 0, length, name.
    if (f[24] != 0) return;
    const uint8_t l = f[25];
    if (l > 32 || 26u + l > static_cast<uint32_t>(len) - 4) return;  // malformed
    Obs o;
    if (l == 0) {
        o.ssid[0] = '\0';  // a broadcast probe: the device is scanning but names no network
    } else {
        memcpy(o.ssid, f + 26, l);
        o.ssid[l] = '\0';
        for (uint8_t i = 0; i < l; ++i) {
            if (static_cast<uint8_t>(o.ssid[i]) < 0x20) return;  // not a printable name
        }
    }
    o.deviceHash = hash32(f + 10, 6);  // the device MAC (addr2)
    o.rssi = static_cast<int8_t>(p->rx_ctrl.rssi);
    o.channel = kChannels[g_channelIdx.load(std::memory_order_relaxed)];
    g_requests.fetch_add(1, std::memory_order_relaxed);
    if (g_queue) xQueueSend(g_queue, &o, 0);
}

void sortProbes() {
    const uint32_t now = millis();
    for (int i = 0; i < g_count; ++i) g_order[i] = i;
    auto before = [now](const Probe& a, const Probe& b) {
        const bool fa = now - a.lastSeen < kFreshMs;
        const bool fb = now - b.lastSeen < kFreshMs;
        if (fa != fb) return fa;
        if (a.devices != b.devices) return a.devices > b.devices;
        return a.requests > b.requests;
    };
    for (int i = 1; i < g_count; ++i) {
        const int v = g_order[i];
        int j = i - 1;
        while (j >= 0 && before(g_pr[v], g_pr[g_order[j]])) {
            g_order[j + 1] = g_order[j];
            --j;
        }
        g_order[j + 1] = v;
    }
}

Probe* slotFor(const char* ssid) {
    for (int i = 0; i < g_count; ++i) {
        if (strcmp(g_pr[i].ssid, ssid) == 0) return &g_pr[i];
    }
    Probe* p;
    if (g_count < kMaxProbes) {
        p = &g_pr[g_count++];
    } else {
        p = &g_pr[0];
        for (int i = 1; i < g_count; ++i) {
            if (g_pr[i].lastSeen < p->lastSeen) p = &g_pr[i];
        }
    }
    memset(p, 0, sizeof(*p));
    strncpy(p->ssid, ssid, sizeof(p->ssid) - 1);
    p->firstSeen = millis();
    p->bestRssi = -128;
    return p;
}

void merge(const Obs& o) {
    Probe* p = slotFor(o.ssid);
    ++p->requests;
    if (o.rssi > p->bestRssi) p->bestRssi = o.rssi;
    p->channel = o.channel;
    p->lastSeen = millis();
    bool known = false;
    for (uint8_t i = 0; i < p->devices && i < 4; ++i) known |= p->deviceHash[i] == o.deviceHash;
    if (!known && p->devices < 4) p->deviceHash[p->devices] = o.deviceHash;
    if (!known && p->devices < 255) ++p->devices;
}

void tune(int idx) {
    g_index = idx;
    g_channelIdx.store(idx, std::memory_order_relaxed);
    esp_wifi_set_channel(kChannels[idx], WIFI_SECOND_CHAN_NONE);
    g_dwellStart = millis();
}

}  // namespace

void start() {
    if (g_running) return;
    wifiradio::claim(&stop);
    if (g_queue == nullptr) g_queue = xQueueCreate(64, sizeof(Obs));
    wifi_promiscuous_filter_t filter {};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;
    esp_wifi_set_promiscuous_filter(&filter);
    esp_wifi_set_promiscuous_rx_cb(&onFrame);
    esp_wifi_set_promiscuous(true);
    g_running = true;
    tune(g_index);
    MLOGI("probes", "started (passive)");
}

void stop() {
    if (!g_running) return;
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_promiscuous_rx_cb(nullptr);
    g_running = false;
    wifiradio::release(&stop);
    MLOGI("probes", "stopped: %d networks asked for", g_count);
}

bool running() { return g_running; }

void poll() {
    if (g_queue) {
        Obs o;
        for (int i = 0; i < 32 && xQueueReceive(g_queue, &o, 0) == pdTRUE; ++i) merge(o);
    }
    if (!g_running) return;
    if (millis() - g_dwellStart >= kDwellMs) {
        sortProbes();
        tune((g_index + 1) % kChannelCount);
    }
}

void clear() {
    g_count = 0;
    g_requests = 0;
}

void ingest(const char* ssid, uint32_t requests, uint8_t devices, int8_t rssi, uint8_t channel) {
    if (ssid == nullptr || ssid[0] == '\0') return;
    Probe* p = slotFor(ssid);
    p->requests = requests;
    p->devices = devices;
    if (rssi > p->bestRssi) p->bestRssi = rssi;
    p->channel = channel;
    p->lastSeen = millis();
    sortProbes();
}

int count() { return g_count; }
const Probe& at(int index) { return g_pr[g_order[index]]; }
bool fresh(const Probe& p) { return millis() - p.lastSeen < kFreshMs; }
uint32_t requests() { return g_requests.load(); }

bool save(char* path, size_t size) {
    if (!files::newPath("probes", "csv", path, size)) return false;
    File fp = SD.open(path, FILE_WRITE);
    if (!fp) return false;
    fp.print("ssid,devices,requests,best_rssi,channel,first_seen,last_seen\n");
    char w1[24], w2[24];
    for (int i = 0; i < g_count; ++i) {
        const Probe& p = at(i);
        struct tm t;
        if (clock::local(t)) {
            time_t a = time(nullptr) - static_cast<time_t>((millis() - p.firstSeen) / 1000);
            localtime_r(&a, &t);
            strftime(w1, sizeof(w1), "%H:%M:%S", &t);
            time_t b = time(nullptr) - static_cast<time_t>((millis() - p.lastSeen) / 1000);
            localtime_r(&b, &t);
            strftime(w2, sizeof(w2), "%H:%M:%S", &t);
        } else {
            snprintf(w1, sizeof(w1), "+%lus", static_cast<unsigned long>(p.firstSeen / 1000));
            snprintf(w2, sizeof(w2), "+%lus", static_cast<unsigned long>(p.lastSeen / 1000));
        }
        fp.print('"');
        for (const char* c = p.ssid; *c; ++c) {
            if (*c == '"') fp.print('"');
            fp.print(*c);
        }
        fp.printf("\",%u,%lu,%d,%u,%s,%s\n", p.devices, static_cast<unsigned long>(p.requests), p.bestRssi,
                  p.channel, w1, w2);
    }
    fp.close();
    MLOGI("probes", "%d networks saved to %s", g_count, path);
    return true;
}

}  // namespace probes

namespace {

void printTable(Output& out) {
    out.printf("  %s, %lu requests, %d networks asked for\r\n", probes::running() ? "listening" : "stopped",
               static_cast<unsigned long>(probes::requests()), probes::count());
    if (probes::count() == 0) return;
    out.println("   #  dBm  devices  requests  network");
    for (int i = 0; i < probes::count(); ++i) {
        const probes::Probe& p = probes::at(i);
        char dev[8];
        snprintf(dev, sizeof(dev), "%u%s", p.devices, p.devices >= 4 ? "+" : "");
        out.printf("  %2d  %4d  %5s   %7lu   %s%s\r\n", i + 1, p.bestRssi, dev, static_cast<unsigned long>(p.requests),
                   p.ssid[0] ? p.ssid : "(no name - scanning)", probes::fresh(p) ? "" : "  [old]");
    }
}

void cmdProbes(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printTable(out);
        return;
    }
    if (equalsIgnoreCase(argv[1], "start")) {
        probes::start();
        out.println("  listening: 'probes' lists the networks devices look for");
    } else if (equalsIgnoreCase(argv[1], "stop")) {
        probes::stop();
        printTable(out);
    } else if (equalsIgnoreCase(argv[1], "scan")) {
        const bool was = probes::running();
        probes::start();
        const uint32_t t0 = millis();
        while (millis() - t0 < 15000) {
            probes::poll();
            delay(20);
        }
        if (!was) probes::stop();
        printTable(out);
    } else if (equalsIgnoreCase(argv[1], "save")) {
        char path[64];
        if (probes::save(path, sizeof(path))) out.printf("  saved to %s\r\n", path);
        else out.println("  not saved: no SD card");
    } else if (equalsIgnoreCase(argv[1], "clear")) {
        probes::clear();
        out.println("  cleared");
    } else {
        out.println("usage: probes [scan | start | stop | save | clear]");
    }
}

class ProbesTool : public Tool {
public:
    const char* id() const override { return "probes"; }
    const char* title() const override { return "Probes"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        probes::g_pr.data();  // the table in PSRAM, before any other task can touch it
        commands.add({"probes", "[scan | start | stop | save | clear]",
                      "Networks the devices around are looking for (passive)", cmdProbes, this});
    }
    void loop() override { probes::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::ProbesTool;
MANTIS_TOOL(ProbesTool)
