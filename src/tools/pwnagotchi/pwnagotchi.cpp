// Mantis - tool "pwnagotchi": Pwnagotchi detector. See pwnagotchi.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "pwnagotchi.h"

#include <Arduino.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/psram.h"
#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "hal/hal.h"
#include "tools/link/link.h"

namespace mantis {

namespace pwnagotchi {

namespace {

// Channels to hop over: 2.4 GHz, and 5 GHz where the chip has it.
constexpr uint8_t kChannels[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
#if CONFIG_SOC_WIFI_SUPPORT_5G
    36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144,
    149, 153, 157, 161, 165,
#endif
};
constexpr int kChannelCount = sizeof(kChannels) / sizeof(kChannels[0]);
constexpr uint32_t kDwellMs = 1500;  // a Pwnagotchi beacons only now and then: dwell long enough to catch it

// ---- handoff from the Wi-Fi task --------------------------------------------------------------

struct RawBeacon {
    uint8_t channel;
    int8_t rssi;
    uint16_t len;
    uint8_t bytes[512];
};
QueueHandle_t g_queue = nullptr;
std::atomic<uint32_t> g_adverts {0};
std::atomic<uint8_t> g_channelNow {1};
std::atomic<uint32_t> g_drops {0};

// Read and written only by the main loop.
PsramBox<Peers> g_peers;  // in PSRAM (core/psram.h)
bool g_running = false;
bool g_remote = false;  // the C5 holds the radio; units arrive through ingest()
bool g_hopping = true;
int g_index = 0;
uint32_t g_dwellStart = 0;

void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
    if (type != WIFI_PKT_MGMT) return;
    const auto* p = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    uint16_t len = p->rx_ctrl.sig_len;
    if (len < 38) return;
    const uint8_t* f = p->payload;
    if (f[0] != 0x80) return;              // beacons only
    if (len > 4) len -= 4;                 // drop the FCS

    // Cheap pre-filter: only a beacon that carries an ID-222 element can be a Pwnagotchi, so we do
    // not flood the queue with every beacon in the air. The full parse runs in poll().
    bool has222 = false;
    int i = 36;
    while (i + 2 <= len) {
        const uint8_t id = f[i];
        const uint8_t l = f[i + 1];
        if (i + 2 + l > len) break;
        if (id == 222) {
            has222 = true;
            break;
        }
        i += 2 + l;
    }
    if (!has222) return;

    RawBeacon b;
    uint16_t n = len > sizeof(b.bytes) ? static_cast<uint16_t>(sizeof(b.bytes)) : len;
    memcpy(b.bytes, f, n);
    b.len = n;
    b.channel = g_channelNow.load(std::memory_order_relaxed);
    b.rssi = p->rx_ctrl.rssi;

    g_adverts.fetch_add(1, std::memory_order_relaxed);
    if (g_queue != nullptr && xQueueSend(g_queue, &b, 0) != pdTRUE) {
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
    if (g_queue == nullptr) g_queue = xQueueCreate(8, sizeof(RawBeacon));
    g_adverts = 0;
    g_drops = 0;
    wifi_promiscuous_filter_t filter {};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;
    esp_wifi_set_promiscuous_filter(&filter);
    esp_wifi_set_promiscuous_rx_cb(&onFrame);
    esp_wifi_set_promiscuous(true);
    g_running = true;
    tune(g_index);
    MLOGI("pwnagotchi", "listening, %s", g_hopping ? "hopping" : "on one channel");
}

}  // namespace

// ---- public -----------------------------------------------------------------------------------

void start() {
    g_hopping = true;
    if (g_running) return;
    if (c5::available()) {  // the C5 listens (5 GHz included) and streams the units it hears
        clear();
        g_remote = true;
        g_running = true;
        c5::pwnagotchiStart(0);  // 0 = hop over the channels
        return;
    }
    begin();
}

void startOn(uint8_t ch) {
    if (c5::available()) {  // the C5 validates the channel (it has 5 GHz, which the S3 cannot even list)
        clear();
        g_hopping = false;
        g_remote = true;
        g_running = true;
        g_channelNow.store(ch, std::memory_order_relaxed);
        c5::pwnagotchiStart(ch);
        return;
    }
    const int idx = channelIndex(ch);
    if (idx < 0) return;
    g_hopping = false;
    g_index = idx;
    if (g_running) tune(idx);
    else begin();
}

void stop() {
    if (!g_running) return;
    if (g_remote) {
        c5::pwnagotchiStop();
        g_remote = false;
        g_running = false;
        return;
    }
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_promiscuous_rx_cb(nullptr);
    g_running = false;
    wifiradio::release(&stop);
    MLOGI("pwnagotchi", "stopped: %d units", count());
}

bool running() { return g_running; }
bool hopping() { return g_hopping; }
uint8_t channel() { return g_channelNow.load(); }

void poll() {
    if (g_remote) return;  // the C5's units arrive over the link, not from a local beacon queue
    if (g_queue != nullptr) {
        RawBeacon b;
        for (int i = 0; i < 8 && xQueueReceive(g_queue, &b, 0) == pdTRUE; ++i) {
            const Advert a = parseBeacon(b.bytes, b.len);
            if (!a.valid) continue;
            const int idx = g_peers->add(a, b.channel, b.rssi, millis());
            if (idx >= 0) {
                MLOGI("pwnagotchi", "unit \"%s\" %02X:%02X:%02X:%02X:%02X:%02X pwnd %lu, channel %u",
                      a.name[0] ? a.name : "?", a.mac[0], a.mac[1], a.mac[2], a.mac[3], a.mac[4], a.mac[5],
                      static_cast<unsigned long>(a.pwndTot), b.channel);
            }
        }
    }
    if (!g_running) return;
    if (g_hopping && millis() - g_dwellStart >= kDwellMs) tune((g_index + 1) % kChannelCount);
}

void clear() { g_peers->reset(); }
int count() { return g_peers->count(); }
const Peers::Peer& peer(int i) { return g_peers->at(i); }
uint32_t advertsSeen() { return g_adverts.load(); }

void ingest(const uint8_t* mac, const char* name, const char* version, uint32_t pwndTot, uint32_t pwndRun,
            uint8_t channel, int8_t rssi) {
    Advert a;
    a.valid = true;
    memcpy(a.mac, mac, 6);
    strncpy(a.name, name, sizeof(a.name) - 1);
    a.name[sizeof(a.name) - 1] = '\0';
    strncpy(a.version, version, sizeof(a.version) - 1);
    a.version[sizeof(a.version) - 1] = '\0';
    a.hasPwndTot = true;
    a.pwndTot = pwndTot;
    a.hasPwndRun = true;
    a.pwndRun = pwndRun;
    g_peers->add(a, channel, rssi, millis());
}

}  // namespace pwnagotchi

// ---- console ----------------------------------------------------------------------------------

namespace {

void printList(Output& out) {
    const int n = pwnagotchi::count();
    if (n == 0) {
        out.println("  no Pwnagotchi units heard yet");
        return;
    }
    const uint32_t now = millis();
    for (int i = 0; i < n; ++i) {
        const pwnagotchi::Peers::Peer& p = pwnagotchi::peer(i);
        const unsigned long ago = (now - p.lastSeenMs) / 1000;
        out.printf("  \"%s\"  %02X:%02X:%02X:%02X:%02X:%02X  pwnd %lu (run %lu)  v%s  ch %u  %d dBm  %lus ago\r\n",
                   p.name[0] ? p.name : "?", p.mac[0], p.mac[1], p.mac[2], p.mac[3], p.mac[4], p.mac[5],
                   static_cast<unsigned long>(p.pwndTot), static_cast<unsigned long>(p.pwndRun),
                   p.version[0] ? p.version : "?", p.channel, p.rssi, ago);
    }
}

void printStatus(Output& out) {
    if (!pwnagotchi::running()) {
        out.println("  stopped. 'pwnagotchi start' listens on every channel, 'pwnagotchi start 1' on one.");
    } else if (pwnagotchi::hopping()) {
        out.printf("  listening, hopping, now on channel %u\r\n", pwnagotchi::channel());
    } else {
        out.printf("  listening on channel %u\r\n", pwnagotchi::channel());
    }
    out.printf("  %lu advertisement beacons, %d unit%s\r\n", static_cast<unsigned long>(pwnagotchi::advertsSeen()),
               pwnagotchi::count(), pwnagotchi::count() == 1 ? "" : "s");
    printList(out);
}

void cmdPwnagotchi(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printStatus(out);
        return;
    }
    const char* sub = argv[1];
    if (equalsIgnoreCase(sub, "start")) {
        if (argc > 2) {
            const uint8_t ch = static_cast<uint8_t>(atoi(argv[2]));
            pwnagotchi::startOn(ch);
            if (!pwnagotchi::running() || pwnagotchi::channel() != ch) {
                out.println("  not a channel of this board");
                return;
            }
        } else {
            pwnagotchi::start();
        }
        printStatus(out);
    } else if (equalsIgnoreCase(sub, "stop")) {
        pwnagotchi::stop();
        out.println("  stopped");
    } else if (equalsIgnoreCase(sub, "clear")) {
        pwnagotchi::clear();
        out.println("  cleared");
    } else {
        out.println("usage: pwnagotchi [start [channel] | stop | clear]");
    }
}

class PwnagotchiTool : public Tool {
public:
    const char* id() const override { return "pwnagotchi"; }
    const char* title() const override { return "Pwnagotchi detector"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        pwnagotchi::g_peers.get();  // in PSRAM, before any other task can touch it
        commands.add({"pwnagotchi", "[start [channel] | stop | clear]",
                      "Detect Pwnagotchi units from their advertisement beacons (receive only)", cmdPwnagotchi,
                      this});
    }
    void loop() override { pwnagotchi::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::PwnagotchiTool;
MANTIS_TOOL(PwnagotchiTool)
