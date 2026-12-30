// Mantis - tool "eapol": passive WPA handshake and PMKID sniffer. See eapol.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "eapol.h"

#include <Arduino.h>
#include <SD.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/psram.h"
#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/link/link.h"
#include "tools/wifiscan/wifiscan.h"

namespace mantis {

namespace eapol {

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
constexpr uint32_t kDwellMs = 300;  // a handshake is quick; stay a while on each channel

// ---- handoff from the Wi-Fi task --------------------------------------------------------------

struct RawEapol {
    uint8_t ap[6];
    uint8_t sta[6];
    uint8_t channel;
    uint16_t len;
    uint8_t bytes[256];
};
QueueHandle_t g_queue = nullptr;
std::atomic<uint32_t> g_frames {0};
std::atomic<uint8_t> g_channelNow {1};
std::atomic<uint32_t> g_drops {0};

// Written and read only by the main loop.
PsramBox<Handshakes> g_hs;  // in PSRAM (core/psram.h)
bool g_running = false;
bool g_hopping = true;
int g_index = 0;
uint32_t g_dwellStart = 0;

// Remote mode: the C5 sniffs and streams the record summaries here (crypto material stays on the C5;
// the hc22000 is generated there on save). These mirror what the screen shows.
bool g_remote = false;
constexpr int kRemoteMax = Handshakes::kMaxRecords;  // hold all the C5 can stream (both in PSRAM)
PsramArray<Handshakes::Record, kRemoteMax> g_remoteRecs;  // in PSRAM (core/psram.h)
int g_remoteCount = 0;

void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
    if (type != WIFI_PKT_DATA) return;
    const auto* p = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    const uint16_t len = p->rx_ctrl.sig_len;  // includes the 4-byte FCS
    if (len < 38) return;
    const uint8_t* f = p->payload;
    int hlen = 24;
    if ((f[0] >> 4) & 0x08) hlen += 2;       // QoS data: a 2-byte QoS control field
    const uint8_t ds = f[1] & 0x03;
    if (ds == 0x03) return;                  // four-address (WDS): no AP/STA pair
    if (len < hlen + 8 + 4) return;
    const uint8_t* llc = f + hlen;
    if (!(llc[0] == 0xAA && llc[1] == 0xAA && llc[2] == 0x03 && llc[6] == 0x88 && llc[7] == 0x8E)) return;

    RawEapol e;
    if (ds == 0x01) {           // to the AP: addr1 = BSSID, addr2 = station
        memcpy(e.ap, f + 4, 6);
        memcpy(e.sta, f + 10, 6);
    } else if (ds == 0x02) {    // from the AP: addr1 = station, addr2 = BSSID
        memcpy(e.sta, f + 4, 6);
        memcpy(e.ap, f + 10, 6);
    } else {
        return;                 // ad-hoc: no infrastructure AP
    }
    const uint16_t end = static_cast<uint16_t>(len - 4);  // drop the FCS
    const int start = hlen + 8;                           // after the LLC/SNAP
    if (end <= start) return;
    uint16_t n = static_cast<uint16_t>(end - start);
    if (n > sizeof(e.bytes)) n = sizeof(e.bytes);
    memcpy(e.bytes, f + start, n);
    e.len = n;
    e.channel = g_channelNow.load(std::memory_order_relaxed);

    g_frames.fetch_add(1, std::memory_order_relaxed);
    if (g_queue != nullptr && xQueueSend(g_queue, &e, 0) != pdTRUE) {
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

// Fill in the ESSID of a record from the scanner table, if it is known there.
void resolveEssid(Handshakes::Record& r) {
    if (r.essid[0] != '\0') return;
    wifiscan::Network net;
    if (wifiscan::find(r.ap, net) && net.ssid[0] != '\0') {
        strncpy(r.essid, net.ssid, sizeof(r.essid) - 1);
        r.essid[sizeof(r.essid) - 1] = '\0';
    }
}

void begin() {
    wifiradio::claim(&stop);
    if (g_queue == nullptr) g_queue = xQueueCreate(8, sizeof(RawEapol));
    g_frames = 0;
    g_drops = 0;
    wifi_promiscuous_filter_t filter {};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_DATA;
    esp_wifi_set_promiscuous_filter(&filter);
    esp_wifi_set_promiscuous_rx_cb(&onFrame);
    esp_wifi_set_promiscuous(true);
    g_running = true;
    tune(g_index);
    MLOGI("eapol", "listening, %s", g_hopping ? "hopping" : "on one channel");
}

}  // namespace

// ---- public -----------------------------------------------------------------------------------

void start() {
    g_hopping = true;
    if (g_running) return;
    if (c5::available()) {
        clearCaptures();
        g_remote = true;
        g_running = true;
        c5::eapolStart(0);  // 0 = hop
        return;
    }
    begin();
}

void startOn(uint8_t ch) {
    if (c5::available()) {  // the C5 locks on the channel (5 GHz included, which the S3 cannot even list)
        clearCaptures();
        g_hopping = false;
        g_remote = true;
        g_running = true;
        g_channelNow.store(ch, std::memory_order_relaxed);
        c5::eapolStart(ch);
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
        c5::eapolStop();
        g_remote = false;
        g_running = false;
        return;
    }
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_promiscuous_rx_cb(nullptr);
    g_running = false;
    wifiradio::release(&stop);
    MLOGI("eapol", "stopped: %d records, %d ready to save", captureCount(), crackableCount());
}

bool running() { return g_running; }
bool hopping() { return g_hopping; }
uint8_t channel() { return g_channelNow.load(); }

void poll() {
    if (g_remote) return;  // the C5's records arrive over the link
    if (g_queue != nullptr) {
        RawEapol e;
        for (int i = 0; i < 16 && xQueueReceive(g_queue, &e, 0) == pdTRUE; ++i) {
            const KeyFrame kf = parseKey(e.bytes, e.len);
            if (!kf.valid) continue;
            wifiscan::Network net;
            const char* essid = (wifiscan::find(e.ap, net) && net.ssid[0] != '\0') ? net.ssid : "";
            const int idx = g_hs->add(e.ap, e.sta, essid, e.channel, kf, e.bytes, e.len);
            if (idx >= 0) {
                MLOGI("eapol", "EAPOL M%u from %02X:%02X:%02X:%02X:%02X:%02X on channel %u", kf.message, e.ap[0],
                      e.ap[1], e.ap[2], e.ap[3], e.ap[4], e.ap[5], e.channel);
            }
        }
    }
    if (!g_running) return;
    if (g_hopping && millis() - g_dwellStart >= kDwellMs) tune((g_index + 1) % kChannelCount);
}

void clearCaptures() {
    g_hs->reset();
    g_remoteCount = 0;
}
int captureCount() { return g_remote ? g_remoteCount : g_hs->count(); }
const Handshakes::Record& capture(int i) { return g_remote ? g_remoteRecs[i] : g_hs->at(i); }
uint32_t eapolFrames() { return g_frames.load(); }

int crackableCount() {
    if (g_remote) {
        int n = 0;
        for (int i = 0; i < g_remoteCount; ++i)
            if (Handshakes::crackable(g_remoteRecs[i])) ++n;
        return n;
    }
    for (int i = 0; i < g_hs->count(); ++i) resolveEssid(const_cast<Handshakes::Record&>(g_hs->at(i)));
    return g_hs->crackableCount();
}

// The master fills a record summary from the C5's stream (no crypto material: that stays on the C5).
void ingestRecord(const uint8_t* ap, const uint8_t* sta, const char* essid, uint8_t channel,
                  uint8_t keyVersion, bool hasPmkid, bool hasAnonce, bool hasM2) {
    Handshakes::Record* r = nullptr;
    for (int i = 0; i < g_remoteCount; ++i) {
        if (memcmp(g_remoteRecs[i].ap, ap, 6) == 0 && memcmp(g_remoteRecs[i].sta, sta, 6) == 0) {
            r = &g_remoteRecs[i];
            break;
        }
    }
    if (r == nullptr) {
        if (g_remoteCount >= kRemoteMax) return;
        r = &g_remoteRecs[g_remoteCount++];
        *r = Handshakes::Record{};
        memcpy(r->ap, ap, 6);
        memcpy(r->sta, sta, 6);
    }
    strncpy(r->essid, essid, sizeof(r->essid) - 1);
    r->essid[sizeof(r->essid) - 1] = '\0';
    r->channel = channel;
    r->keyVersion = keyVersion;
    r->hasPmkid = hasPmkid;
    r->hasAnonce = hasAnonce;
    r->hasM2 = hasM2;
    r->used = true;
}

bool save(char* path, size_t size) {
    if (!sdcard::mounted()) return false;
    if (g_remote) {  // the C5 holds the crypto: it generates the hc22000 and streams it to our SD
        if (crackableCount() == 0) return false;
        return c5::eapolSave(path, size);
    }
    int ready = crackableCount();  // also resolves any ESSIDs now known to the scanner
    if (ready == 0) return false;
    char p[64];
    if (!files::newPath("handshakes", "hc22000", p, sizeof(p))) return false;
    File f = SD.open(p, FILE_WRITE);
    if (!f) return false;
    char line[2 * Handshakes::kMaxEapol + 256];
    int written = 0;
    for (int i = 0; i < g_hs->count(); ++i) {
        const int n = Handshakes::toHc22000(g_hs->at(i), line, sizeof(line));
        if (n > 0) {
            f.print(line);
            written += n;
        }
    }
    f.close();
    if (path != nullptr && size > 0) {
        strncpy(path, p, size - 1);
        path[size - 1] = '\0';
    }
    MLOGI("eapol", "saved %d hashcat lines to %s", written, p);
    return written > 0;
}

}  // namespace eapol

// ---- console ----------------------------------------------------------------------------------

namespace {

void macText(const uint8_t* m, char* buf, size_t size) {
    snprintf(buf, size, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

const char* recordState(const eapol::Handshakes::Record& r) {
    const bool full = r.hasAnonce && r.hasM2;
    if (r.hasPmkid && full) return "PMKID + handshake";
    if (full) return "handshake";
    if (r.hasPmkid) return "PMKID";
    if (r.hasAnonce) return "M1 only";
    if (r.hasM2) return "M2 only";
    return "partial";
}

void printList(Output& out) {
    const int n = eapol::captureCount();
    if (n == 0) {
        out.println("  nothing captured yet");
        return;
    }
    char ap[18], sta[18];
    for (int i = 0; i < n; ++i) {
        const eapol::Handshakes::Record& r = eapol::capture(i);
        macText(r.ap, ap, sizeof(ap));
        macText(r.sta, sta, sizeof(sta));
        out.printf("  %-18s %-18s ch %-3u %-18s %s\r\n", ap, sta, r.channel, recordState(r),
                   r.essid[0] ? r.essid : "(ssid unknown)");
    }
}

void printStatus(Output& out) {
    if (!eapol::running()) {
        out.println("  stopped. 'eapol start' listens on every channel, 'eapol start 6' on one.");
    } else if (eapol::hopping()) {
        out.printf("  listening, hopping, now on channel %u\r\n", eapol::channel());
    } else {
        out.printf("  listening on channel %u\r\n", eapol::channel());
    }
    out.printf("  %lu EAPOL frames, %d records, %d ready to save\r\n",
               static_cast<unsigned long>(eapol::eapolFrames()), eapol::captureCount(), eapol::crackableCount());
    printList(out);
    out.println("  'eapol save' writes the handshakes for hashcat (mode 22000). Authorized networks only.");
}

void cmdEapol(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printStatus(out);
        return;
    }
    const char* sub = argv[1];
    if (equalsIgnoreCase(sub, "start")) {
        if (argc > 2) {
            const uint8_t ch = static_cast<uint8_t>(atoi(argv[2]));
            eapol::startOn(ch);
            if (!eapol::running() || eapol::channel() != ch) {
                out.println("  not a channel of this board");
                return;
            }
        } else {
            eapol::start();
        }
        printStatus(out);
    } else if (equalsIgnoreCase(sub, "stop")) {
        eapol::stop();
        out.println("  stopped");
    } else if (equalsIgnoreCase(sub, "save")) {
        char path[64];
        if (eapol::save(path, sizeof(path))) {
            out.printf("  saved %s\r\n", path);
            out.println("  crack with:  hashcat -m 22000 <file> <wordlist>");
        } else if (!sdcard::mounted()) {
            out.println("  no SD card");
        } else {
            out.println("  nothing to save yet (need a PMKID or a full handshake, and the network's name)");
            out.println("  run 'wifi scan' so the network name is known, then try again");
        }
    } else if (equalsIgnoreCase(sub, "clear")) {
        eapol::clearCaptures();
        out.println("  cleared");
    } else {
        out.println("usage: eapol [start [channel] | stop | save | clear]");
    }
}

class EapolTool : public Tool {
public:
    const char* id() const override { return "eapol"; }
    const char* title() const override { return "Handshake sniffer"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        eapol::g_remoteRecs.data();  // the table in PSRAM, before any other task can touch it
        eapol::g_hs.get();  // in PSRAM, before any other task can touch it
        commands.add({"eapol", "[start [channel] | stop | save | clear]",
                      "Sniff WPA handshakes and PMKIDs, save for hashcat (receive only)", cmdEapol, this});
    }
    void loop() override { eapol::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::EapolTool;
MANTIS_TOOL(EapolTool)
