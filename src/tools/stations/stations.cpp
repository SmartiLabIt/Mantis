// Mantis - tool "stations": Wi-Fi station (client) tracker, receive only.
// Command: stations. Guide: docs/tools/stations.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "stations.h"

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

namespace stations {

namespace {

constexpr uint8_t kChannels[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
#if CONFIG_SOC_WIFI_SUPPORT_5G
    36, 40, 44, 48, 52, 56, 60, 64, 149, 153, 157, 161, 165,
#endif
};
constexpr int kChannelCount = sizeof(kChannels) / sizeof(kChannels[0]);
constexpr uint32_t kDwellMs = 300;

// What the Wi-Fi task hands to the main loop for one frame of interest.
struct Obs {
    uint8_t mac[6];
    int8_t rssi;
    uint8_t channel;
    uint8_t bssid[6];
    bool hasAp;
    char probe[33];
};

PsramArray<Station, kMaxStations> g_st;  // in PSRAM (core/psram.h)
// The display order, in PSRAM with the table (core/psram.h).
PsramArray<int, kMaxStations> g_order;
int g_count = 0;
bool g_running = false;
std::atomic<uint32_t> g_frames {0};
QueueHandle_t g_queue = nullptr;
std::atomic<int> g_channelIdx {0};
int g_index = 0;
uint32_t g_dwellStart = 0;

bool isGroup(const uint8_t* m) { return (m[0] & 0x01) != 0; }   // broadcast or multicast
bool isZero(const uint8_t* m) {
    for (int i = 0; i < 6; ++i) {
        if (m[i]) return false;
    }
    return true;
}

void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
    const auto* p = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    const uint16_t len = p->rx_ctrl.sig_len;
    if (len < 24) return;
    g_frames.fetch_add(1, std::memory_order_relaxed);
    const uint8_t* f = p->payload;
    const uint8_t ftype = (f[0] >> 2) & 0x03;
    const uint8_t subtype = f[0] >> 4;
    const bool toDS = f[1] & 0x01;
    const bool fromDS = f[1] & 0x02;

    Obs o;
    o.rssi = static_cast<int8_t>(p->rx_ctrl.rssi);
    o.channel = kChannels[g_channelIdx.load(std::memory_order_relaxed)];
    o.hasAp = false;
    o.probe[0] = '\0';
    const uint8_t* station = nullptr;

    if (ftype == 0x00) {  // management
        if (subtype == 4) {  // probe request: addr2 is the device, the SSID is the first element
            station = f + 10;
            if (len >= 26 && f[24] == 0 && f[25] <= 32) {
                const uint8_t l = f[25];
                if (26 + l <= len - 4) {
                    memcpy(o.probe, f + 26, l);
                    o.probe[l] = '\0';
                }
            }
        } else {
            return;  // other management frames come mostly from access points
        }
    } else if (ftype == 0x02) {  // data
        if (toDS && !fromDS) {       // device -> AP
            station = f + 10;        // addr2 = source (the device)
            memcpy(o.bssid, f + 4, 6);
            o.hasAp = true;
        } else if (!toDS && fromDS) {  // AP -> device
            station = f + 4;         // addr1 = destination (the device)
            memcpy(o.bssid, f + 10, 6);
            o.hasAp = true;
        } else {
            return;  // ad-hoc or WDS
        }
    } else {
        return;  // control frames: no reliable device address
    }

    if (station == nullptr || isGroup(station) || isZero(station)) return;
    memcpy(o.mac, station, 6);
    if (g_queue) xQueueSend(g_queue, &o, 0);
}

void sortStations() {
    const uint32_t now = millis();
    for (int i = 0; i < g_count; ++i) g_order[i] = i;
    auto before = [now](const Station& a, const Station& b) {
        const bool fa = now - a.lastSeen < kFreshMs;
        const bool fb = now - b.lastSeen < kFreshMs;
        if (fa != fb) return fa;
        return a.rssi > b.rssi;
    };
    for (int i = 1; i < g_count; ++i) {
        const int v = g_order[i];
        int j = i - 1;
        while (j >= 0 && before(g_st[v], g_st[g_order[j]])) {
            g_order[j + 1] = g_order[j];
            --j;
        }
        g_order[j + 1] = v;
    }
}

Station* slotFor(const uint8_t* mac) {
    for (int i = 0; i < g_count; ++i) {
        if (memcmp(g_st[i].mac, mac, 6) == 0) return &g_st[i];
    }
    Station* s;
    if (g_count < kMaxStations) {
        s = &g_st[g_count++];
    } else {
        s = &g_st[0];
        for (int i = 1; i < g_count; ++i) {
            if (g_st[i].lastSeen < s->lastSeen) s = &g_st[i];
        }
    }
    memset(s, 0, sizeof(*s));
    memcpy(s->mac, mac, 6);
    s->randomMac = (mac[0] & 0x02) != 0;
    s->firstSeen = millis();
    s->bestRssi = -128;
    return s;
}

void merge(const Obs& o) {
    Station* s = slotFor(o.mac);
    s->rssi = o.rssi;
    if (o.rssi > s->bestRssi) s->bestRssi = o.rssi;
    s->channel = o.channel;
    if (o.hasAp && !isGroup(o.bssid) && !isZero(o.bssid)) {
        memcpy(s->bssid, o.bssid, 6);
        s->hasAp = true;
    }
    if (o.probe[0]) strncpy(s->probe, o.probe, sizeof(s->probe) - 1);
    s->lastSeen = millis();
    ++s->packets;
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
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA;
    esp_wifi_set_promiscuous_filter(&filter);
    esp_wifi_set_promiscuous_rx_cb(&onFrame);
    esp_wifi_set_promiscuous(true);
    g_running = true;
    tune(g_index);
    MLOGI("stations", "started (passive)");
}

void stop() {
    if (!g_running) return;
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_promiscuous_rx_cb(nullptr);
    g_running = false;
    wifiradio::release(&stop);
    MLOGI("stations", "stopped: %d devices", g_count);
}

bool running() { return g_running; }

void poll() {
    if (g_queue) {
        Obs o;
        for (int i = 0; i < 32 && xQueueReceive(g_queue, &o, 0) == pdTRUE; ++i) merge(o);
    }
    if (!g_running) return;
    const uint32_t now = millis();
    if (now - g_dwellStart >= kDwellMs) {
        sortStations();
        tune((g_index + 1) % kChannelCount);
    }
}

void clear() {
    g_count = 0;
    g_frames = 0;
}

void ingest(const uint8_t mac[6], int8_t rssi, uint8_t channel, const uint8_t bssid[6], bool hasAp,
            const char* probe) {
    Station* s = slotFor(mac);  // sets mac/randomMac/firstSeen/bestRssi on a new slot
    s->rssi = rssi;
    if (rssi > s->bestRssi) s->bestRssi = rssi;
    s->channel = channel;
    if (hasAp) {
        memcpy(s->bssid, bssid, 6);
        s->hasAp = true;
    }
    if (probe && probe[0]) strlcpy(s->probe, probe, sizeof(s->probe));
    s->lastSeen = millis();
    ++s->packets;
    sortStations();
}

int count() { return g_count; }
const Station& at(int index) { return g_st[g_order[index]]; }
bool fresh(const Station& s) { return millis() - s.lastSeen < kFreshMs; }
uint32_t frames() { return g_frames.load(); }

const char* vendor(const Station& s) {
    if (s.randomMac) return "";
    const uint32_t oui = (static_cast<uint32_t>(s.mac[0]) << 16) | (s.mac[1] << 8) | s.mac[2];
    switch (oui) {
        case 0x001A11: case 0x3C5AB4: case 0x9C5C8E: case 0xF4F5E8: return "Google";
        case 0x0017F2: case 0x3C0754: case 0x6C4008: case 0xA85C2C: case 0xDC2B2A: return "Apple";
        case 0x002567: case 0x5CF5DA: case 0x8425DB: case 0xE8508B: return "Samsung";
        case 0x001A2B: case 0x0024D7: case 0x7CB27D: return "Intel";
        case 0x18FE34: case 0x240AC4: case 0x2462AB: return "Espressif";
        case 0x0012FB: case 0x842519: return "Sony";
        case 0x00037F: case 0xD46E0E: return "Huawei";
        default: return "?";
    }
}

bool save(char* path, size_t size) {
    if (!files::newPath("stations", "csv", path, size)) return false;
    File fp = SD.open(path, FILE_WRITE);
    if (!fp) return false;
    fp.print("mac,random,vendor,rssi_last,rssi_best,channel,bssid,probe,packets,first_seen,last_seen\n");
    char when1[24], when2[24];
    for (int i = 0; i < g_count; ++i) {
        const Station& s = at(i);
        struct tm t;
        if (clock::local(t)) {
            time_t a = time(nullptr) - static_cast<time_t>((millis() - s.firstSeen) / 1000);
            localtime_r(&a, &t);
            strftime(when1, sizeof(when1), "%H:%M:%S", &t);
            time_t b = time(nullptr) - static_cast<time_t>((millis() - s.lastSeen) / 1000);
            localtime_r(&b, &t);
            strftime(when2, sizeof(when2), "%H:%M:%S", &t);
        } else {
            snprintf(when1, sizeof(when1), "+%lus", static_cast<unsigned long>(s.firstSeen / 1000));
            snprintf(when2, sizeof(when2), "+%lus", static_cast<unsigned long>(s.lastSeen / 1000));
        }
        char bssid[18] = "";
        if (s.hasAp) snprintf(bssid, sizeof(bssid), "%02X:%02X:%02X:%02X:%02X:%02X", s.bssid[0], s.bssid[1],
                              s.bssid[2], s.bssid[3], s.bssid[4], s.bssid[5]);
        fp.printf("%02X:%02X:%02X:%02X:%02X:%02X,%s,%s,%d,%d,%u,%s,\"%s\",%lu,%s,%s\n", s.mac[0], s.mac[1], s.mac[2],
                  s.mac[3], s.mac[4], s.mac[5], s.randomMac ? "yes" : "no", vendor(s), s.rssi, s.bestRssi, s.channel,
                  bssid, s.probe, static_cast<unsigned long>(s.packets), when1, when2);
    }
    fp.close();
    MLOGI("stations", "%d devices saved to %s", g_count, path);
    return true;
}

}  // namespace stations

namespace {

void printTable(Output& out) {
    out.printf("  %s, %lu frames, %d devices\r\n", stations::running() ? "listening" : "stopped",
               static_cast<unsigned long>(stations::frames()), stations::count());
    if (stations::count() == 0) return;
    out.println("   #  dBm  device             maker     joined / looking for");
    for (int i = 0; i < stations::count(); ++i) {
        const stations::Station& s = stations::at(i);
        char what[48];
        if (s.hasAp) {
            snprintf(what, sizeof(what), "AP %02X:%02X:%02X:%02X:%02X:%02X", s.bssid[0], s.bssid[1], s.bssid[2],
                     s.bssid[3], s.bssid[4], s.bssid[5]);
        } else if (s.probe[0]) {
            snprintf(what, sizeof(what), "wants \"%s\"", s.probe);
        } else {
            what[0] = '\0';
        }
        out.printf("  %2d  %4d  %02X:%02X:%02X:%02X:%02X:%02X  %-8s  %s%s\r\n", i + 1, s.rssi, s.mac[0], s.mac[1],
                   s.mac[2], s.mac[3], s.mac[4], s.mac[5], s.randomMac ? "(random)" : stations::vendor(s), what,
                   stations::fresh(s) ? "" : "  [gone]");
    }
}

void cmdStations(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printTable(out);
        return;
    }
    if (equalsIgnoreCase(argv[1], "start")) {
        stations::start();
        out.println("  listening: 'stations' lists the devices, 'stations stop' stops");
    } else if (equalsIgnoreCase(argv[1], "stop")) {
        stations::stop();
        printTable(out);
    } else if (equalsIgnoreCase(argv[1], "scan")) {
        const bool was = stations::running();
        stations::start();
        const uint32_t t0 = millis();
        while (millis() - t0 < 12000) {
            stations::poll();
            delay(20);
        }
        if (!was) stations::stop();
        printTable(out);
    } else if (equalsIgnoreCase(argv[1], "save")) {
        char path[64];
        if (stations::save(path, sizeof(path))) out.printf("  saved to %s\r\n", path);
        else out.println("  not saved: no SD card");
    } else if (equalsIgnoreCase(argv[1], "clear")) {
        stations::clear();
        out.println("  cleared");
    } else {
        out.println("usage: stations [scan | start | stop | save | clear]");
    }
}

class StationsTool : public Tool {
public:
    const char* id() const override { return "stations"; }
    const char* title() const override { return "Devices"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        stations::g_st.data();  // the table in PSRAM, before any other task can touch it
        commands.add({"stations", "[scan | start | stop | save | clear]",
                      "Wi-Fi devices (clients) around and what they look for (passive)", cmdStations, this});
    }
    void loop() override { stations::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::StationsTool;
MANTIS_TOOL(StationsTool)
