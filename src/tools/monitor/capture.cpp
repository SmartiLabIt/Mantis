// Mantis - capture of the frames received by the monitor to the SD card, PCAP format.
//
// The task of the Wi-Fi driver copies each frame into a ring buffer (512 KB in PSRAM, 48 KB
// without); a task of its own empties the buffer into the file. When the card cannot keep up the
// buffer fills and frames are counted as dropped, never waited for.
//
// The file uses the radiotap link type (127): each frame carries its channel and its signal,
// which Wireshark shows. Guide: docs/tools/monitor.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <Arduino.h>
#include <SD.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/ringbuf.h>
#include <freertos/semphr.h>
#include <sys/time.h>

#include <atomic>
#include <cstring>

#include "core/files.h"
#include "core/log.h"
#include "hal/hal.h"
#include "tools/monitor/capture_feed.h"
#include "tools/monitor/monitor.h"

namespace mantis::capture {

namespace {

constexpr size_t kRingPsram = 512 * 1024;
constexpr size_t kRingInternal = 16 * 1024;  // only a board with no PSRAM (both ours have it): keep RAM for Wi-Fi RX
constexpr uint16_t kMinSnap = 64;
constexpr uint16_t kMaxSnap = 2346;  // the largest 802.11 frame

// What the Wi-Fi task puts in the ring buffer before each frame.
struct Item {
    uint32_t sec;
    uint32_t usec;
    uint16_t caplen;     // bytes kept
    uint16_t len;        // bytes of the frame, without the FCS
    int8_t rssi;
    uint8_t channel;
    uint8_t pad[2];
};

struct __attribute__((packed)) PcapHeader {
    uint32_t magic;      // 0xA1B2C3D4: microseconds, native byte order
    uint16_t major;
    uint16_t minor;
    int32_t zone;
    uint32_t sigfigs;
    uint32_t snaplen;
    uint32_t network;    // 127: IEEE 802.11 with a radiotap header
};

struct __attribute__((packed)) PcapRecord {
    uint32_t sec;
    uint32_t usec;
    uint32_t incl;
    uint32_t orig;
};

// Radiotap: flags (bit 1), channel (bit 3), antenna signal in dBm (bit 5). 15 bytes.
struct __attribute__((packed)) Radiotap {
    uint8_t version;
    uint8_t pad;
    uint16_t length;
    uint32_t present;
    uint8_t flags;       // 0x10 would mean "the frame ends with its FCS": never set here
    uint8_t align;       // the channel field starts on an even byte
    uint16_t frequency;  // MHz
    uint16_t channelFlags;
    int8_t signal;
};
static_assert(sizeof(Radiotap) == 15, "radiotap header must be 15 bytes");

RingbufHandle_t g_ring = nullptr;
bool g_ringInPsram = false;
TaskHandle_t g_task = nullptr;
SemaphoreHandle_t g_done = nullptr;
std::atomic<bool> g_running {false};
std::atomic<uint32_t> g_packets {0};
std::atomic<uint32_t> g_bytes {0};
std::atomic<uint32_t> g_dropped {0};
uint16_t g_snap = 512;
char g_path[64] = "";
int64_t g_epochOffsetUs = 0;  // wall clock minus esp_timer, taken at start
File g_file;
Sink g_sink = nullptr;  // set => stream the PCAP to the sink instead of the SD card
bool g_eapolOnly = false;  // set => keep only EAPOL frames (a WPA handshake), not all traffic

// Writes one chunk of the PCAP, either over the link (sink) or to the SD card.
void emit(const void* data, size_t len) {
    if (g_sink) g_sink(static_cast<const uint8_t*>(data), len);
    else g_file.write(static_cast<const uint8_t*>(data), len);
}

uint16_t frequency(uint8_t channel) {
    if (channel == 14) return 2484;
    if (channel <= 13) return static_cast<uint16_t>(2407 + 5 * channel);
    return static_cast<uint16_t>(5000 + 5 * channel);
}

void writer(void*) {
    uint32_t lastFlush = millis();
    for (;;) {
        size_t size = 0;
        void* raw = xRingbufferReceive(g_ring, &size, pdMS_TO_TICKS(100));
        if (raw != nullptr) {
            const Item* it = static_cast<const Item*>(raw);
            const uint8_t* frame = static_cast<const uint8_t*>(raw) + sizeof(Item);
            Radiotap rt {};
            rt.length = sizeof(Radiotap);
            rt.present = (1u << 1) | (1u << 3) | (1u << 5);
            rt.flags = 0x00;  // no FCS at the end: the driver does not deliver a valid one
            rt.frequency = frequency(it->channel);
            rt.channelFlags = it->channel > 14 ? 0x0100 : 0x0080;  // 5 GHz : 2.4 GHz
            rt.signal = it->rssi;
            PcapRecord rec {it->sec, it->usec, static_cast<uint32_t>(sizeof(rt) + it->caplen),
                            static_cast<uint32_t>(sizeof(rt) + it->len)};
            emit(&rec, sizeof(rec));
            emit(&rt, sizeof(rt));
            emit(frame, it->caplen);
            g_bytes.fetch_add(sizeof(rec) + sizeof(rt) + it->caplen, std::memory_order_relaxed);
            g_packets.fetch_add(1, std::memory_order_relaxed);
            vRingbufferReturnItem(g_ring, raw);
        } else if (!g_running.load()) {
            break;  // stopped, and the buffer is empty
        }
        if (!g_sink && millis() - lastFlush > 2000) {
            g_file.flush();
            lastFlush = millis();
        }
    }
    if (!g_sink) g_file.close();
    xSemaphoreGive(g_done);
    vTaskDelete(nullptr);
}

void deleteRing() {
    if (g_ring == nullptr) return;
    if (g_ringInPsram) vRingbufferDeleteWithCaps(g_ring);
    else vRingbufferDelete(g_ring);
    g_ring = nullptr;
}

// True if the frame carries an EAPOL (WPA handshake) payload: a data frame whose LLC/SNAP has
// ethertype 0x888E. Lets a handshake capture keep only the few frames that matter, so even over the
// slow inter-board link, and on a RAM-tight board like the C5, a handshake fits with room to spare.
bool isEapol(const uint8_t* f, uint16_t len) {
    if (len < 34) return false;
    if (((f[0] >> 2) & 0x3) != 2) return false;  // not a data frame
    int hlen = 24;
    if ((f[0] >> 4) & 0x08) hlen += 2;             // QoS data: 2-byte QoS control
    if ((f[1] & 0x03) == 0x03) hlen += 6;          // four-address (WDS) frame
    if (len < hlen + 8) return false;
    const uint8_t* llc = f + hlen;
    return llc[0] == 0xAA && llc[1] == 0xAA && llc[2] == 0x03 && llc[6] == 0x88 && llc[7] == 0x8E;
}

}  // namespace

void feed(const wifi_promiscuous_pkt_t* pkt, uint16_t len, uint8_t channel) {
    if (!g_running.load(std::memory_order_relaxed) || g_ring == nullptr) return;
    if (len == 0 || len > kMaxSnap) return;
    if (g_eapolOnly && !isEapol(pkt->payload, len)) return;  // handshake capture: keep only EAPOL frames
    const uint16_t cap = len < g_snap ? len : g_snap;
    void* slot = nullptr;
    if (xRingbufferSendAcquire(g_ring, &slot, sizeof(Item) + cap, 0) != pdTRUE || slot == nullptr) {
        g_dropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    Item* it = static_cast<Item*>(slot);
    const int64_t t = esp_timer_get_time() + g_epochOffsetUs;
    it->sec = static_cast<uint32_t>(t / 1000000);
    it->usec = static_cast<uint32_t>(t % 1000000);
    it->caplen = cap;
    it->len = len;
    it->rssi = static_cast<int8_t>(pkt->rx_ctrl.rssi);
    it->channel = channel;
    memcpy(it + 1, pkt->payload, cap);
    xRingbufferSendComplete(g_ring, slot);
}

bool start(char* path, size_t size) {
    if (g_running) {
        snprintf(path, size, "%s", g_path);
        return true;
    }
    const PcapHeader header {0xA1B2C3D4u, 2, 4, 0, 0, static_cast<uint32_t>(g_snap + sizeof(Radiotap)), 127};
    if (g_sink) {
        snprintf(g_path, sizeof(g_path), "(C5->S3)");  // no SD here; the bytes stream over the link
        emit(&header, sizeof(header));
    } else {
        if (!files::newPath("cap", "pcap", g_path, sizeof(g_path))) return false;
        g_file = SD.open(g_path, FILE_WRITE);
        if (!g_file) return false;
        g_file.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header));
    }

    g_ringInPsram = hal::has(hal::CapPsram);
    g_ring = g_ringInPsram ? xRingbufferCreateWithCaps(kRingPsram, RINGBUF_TYPE_NOSPLIT, MALLOC_CAP_SPIRAM)
                           : xRingbufferCreate(kRingInternal, RINGBUF_TYPE_NOSPLIT);
    if (g_ring == nullptr) {
        if (!g_sink) { g_file.close(); SD.remove(g_path); }
        return false;
    }
    if (g_done == nullptr) g_done = xSemaphoreCreateBinary();

    timeval tv;
    gettimeofday(&tv, nullptr);
    g_epochOffsetUs = static_cast<int64_t>(tv.tv_sec) * 1000000 + tv.tv_usec - esp_timer_get_time();
    g_packets = 0;
    g_bytes = sizeof(header);
    g_dropped = 0;
    g_running = true;
    if (xTaskCreate(writer, "mantis-pcap", 4096, nullptr, 2, &g_task) != pdPASS) {
        g_running = false;
        deleteRing();
        if (!g_sink) { g_file.close(); SD.remove(g_path); }
        return false;
    }
    if (!monitor::running()) monitor::start();
    snprintf(path, size, "%s", g_path);
    MLOGI("capture", "started: %s, %u bytes per frame", g_path, g_snap);
    return true;
}

void stop() {
    if (!g_running) return;
    g_running = false;
    vTaskDelay(pdMS_TO_TICKS(20));  // a frame being copied by the Wi-Fi task gets done
    xSemaphoreTake(g_done, pdMS_TO_TICKS(5000));  // the writer empties the buffer and closes the file
    deleteRing();
    g_task = nullptr;
    MLOGI("capture", "saved %s: %lu frames, %lu KB, %lu dropped", g_path, static_cast<unsigned long>(g_packets.load()),
          static_cast<unsigned long>(g_bytes.load() / 1024), static_cast<unsigned long>(g_dropped.load()));
}

bool running() { return g_running; }
const char* path() { return g_path; }
uint32_t packets() { return g_packets; }
uint32_t bytes() { return g_bytes; }
uint32_t dropped() { return g_dropped; }

void setSnap(uint16_t bytes) {
    if (g_running) return;  // the file header already says the size
    g_snap = bytes < kMinSnap ? kMinSnap : bytes > kMaxSnap ? kMaxSnap : bytes;
}

uint16_t snap() { return g_snap; }

void setSink(Sink s) { g_sink = s; }
void setEapolOnly(bool on) { g_eapolOnly = on; }

}  // namespace mantis::capture
