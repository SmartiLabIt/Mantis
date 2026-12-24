// Mantis - tool "monitor": Wi-Fi packet monitor and attack detection, receive only.
// Commands: monitor, capture. Guide: docs/tools/monitor.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "monitor.h"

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
#include "core/clock.h"
#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "mantis_detect.h"
#include "tools/link/link.h"
#include "tools/monitor/capture_feed.h"

namespace mantis {

namespace monitor {

namespace {

// ---- channels ---------------------------------------------------------------------------------

constexpr uint8_t kChannels[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
#if CONFIG_SOC_WIFI_SUPPORT_5G
    36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144,
    149, 153, 157, 161, 165,
#endif
};
constexpr int kChannelCount = sizeof(kChannels) / sizeof(kChannels[0]);

// ---- written by the task of the Wi-Fi driver --------------------------------------------------

std::atomic<uint32_t> g_frames[kChannelCount];
std::atomic<uint32_t> g_total {0}, g_mgmt {0}, g_ctrl {0}, g_data {0};
std::atomic<uint32_t> g_beacons {0}, g_probes {0}, g_deauths {0};
std::atomic<uint32_t> g_eapol {0};  // WPA handshake frames (EAPOL)
std::atomic<int> g_tuned {0};
std::atomic<uint32_t> g_eventDrops {0};

// Management frames worth a closer look, handed to the main loop.
struct Event {
    uint8_t subtype;      // 8 beacon, 5 probe response, 12 deauthentication, 10 disassociation
    uint8_t channel;
    bool protectedNet;    // beacon and probe response: the privacy bit
    uint8_t dst[6];
    uint8_t src[6];
    uint8_t bssid[6];
    char ssid[33];
};
QueueHandle_t g_events = nullptr;

constexpr uint8_t kBeacon = 8, kProbeRequest = 4, kProbeResponse = 5, kDeauth = 12, kDisassoc = 10;

void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
    const auto* p = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    const uint16_t len = p->rx_ctrl.sig_len;  // with the 4 bytes of the FCS
    const int idx = g_tuned.load(std::memory_order_relaxed);
    g_frames[idx].fetch_add(1, std::memory_order_relaxed);
    g_total.fetch_add(1, std::memory_order_relaxed);
    switch (type) {
        case WIFI_PKT_MGMT: g_mgmt.fetch_add(1, std::memory_order_relaxed); break;
        case WIFI_PKT_CTRL: g_ctrl.fetch_add(1, std::memory_order_relaxed); break;
        case WIFI_PKT_DATA: g_data.fetch_add(1, std::memory_order_relaxed); break;
        default: break;
    }
    // The length counts the 4 bytes of the FCS, but the driver does not deliver a valid FCS there:
    // the capture leaves them out, or Wireshark would mark every frame as damaged.
    if (len > 4) capture::feed(p, static_cast<uint16_t>(len - 4), kChannels[idx]);

    // EAPOL (the WPA handshake): a data frame whose LLC/SNAP carries ethertype 0x888E.
    if (type == WIFI_PKT_DATA && len >= 34) {
        const uint8_t* f = p->payload;
        int hlen = 24;
        if ((f[0] >> 4) & 0x08) hlen += 2;              // QoS data: a 2-byte QoS control field
        if ((f[1] & 0x03) == 0x03) hlen += 6;           // four-address frame (WDS)
        if (len >= hlen + 8) {
            const uint8_t* llc = f + hlen;
            if (llc[0] == 0xAA && llc[1] == 0xAA && llc[2] == 0x03 && llc[6] == 0x88 && llc[7] == 0x8E) {
                g_eapol.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    if (type != WIFI_PKT_MGMT || len < 28) return;
    const uint8_t* f = p->payload;
    const uint8_t subtype = f[0] >> 4;
    if (subtype == kProbeRequest) {
        g_probes.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    const bool deauth = subtype == kDeauth || subtype == kDisassoc;
    if (subtype == kBeacon) g_beacons.fetch_add(1, std::memory_order_relaxed);
    if (deauth) g_deauths.fetch_add(1, std::memory_order_relaxed);
    if ((subtype != kBeacon && subtype != kProbeResponse && !deauth) || g_events == nullptr) return;

    Event e;
    e.subtype = subtype;
    e.channel = kChannels[idx];
    e.protectedNet = false;
    e.ssid[0] = '\0';
    memcpy(e.dst, f + 4, 6);
    memcpy(e.src, f + 10, 6);
    memcpy(e.bssid, f + 16, 6);
    if (!deauth && len >= 42) {
        // After the header (24) come timestamp (8), interval (2), capabilities (2), then the
        // elements; the first one is the SSID.
        const uint16_t end = static_cast<uint16_t>(len - 4);  // without the FCS
        e.protectedNet = (f[34] & 0x10) != 0;
        if (f[36] == 0) {
            uint8_t l = f[37] > 32 ? 32 : f[37];
            if (38 + l <= end) {
                memcpy(e.ssid, f + 38, l);
                e.ssid[l] = '\0';
            }
        }
    }
    if (xQueueSend(g_events, &e, 0) != pdTRUE) g_eventDrops.fetch_add(1, std::memory_order_relaxed);
}

// ---- state of the main loop -------------------------------------------------------------------

bool g_running = false;
bool g_hopping = true;
int g_index = 0;
uint32_t g_dwellStart = 0;
uint32_t g_dwellFrames = 0;
uint32_t g_rate[kChannelCount] = {};
uint32_t g_secondStart = 0;
uint32_t g_startedAt = 0;
uint32_t g_prev[7] = {};  // totals at the start of the second: all, mgmt, ctrl, data, beacons, probes, deauths
Rates g_rates {};
uint16_t g_hist[kHistory] = {};
int g_histCount = 0;
int g_histHead = 0;

PsramArray<Alert, kMaxAlerts> g_alerts;  // in PSRAM (core/psram.h)
int g_alertCount = 0;
int g_alertHead = 0;  // next slot to write

// Band: the two-board Monitor runs on the C5 and shows one band at a time, 2.4 or 5 GHz, so it hops
// only within that band's channels.
int g_band = 1;              // 1 = 2.4 GHz, 2 = 5 GHz
int g_bandLo = 0;
int g_bandHi = kChannelCount;

// Remote mode: this board (the S3) shows the Monitor the C5 runs; it mirrors the streamed figures.
bool g_remote = false;
constexpr int kMaxRemoteChannels = 40;
Rates g_remoteRates {};
uint8_t g_remoteChannels[kMaxRemoteChannels] = {};
uint32_t g_remoteChanRates[kMaxRemoteChannels] = {};
int g_remoteChanCount = 0;
uint8_t g_remoteChannel = 1;
uint32_t g_remoteEapol = 0;
PsramArray<Alert, kMaxAlerts> g_remoteAlerts;  // in PSRAM (core/psram.h)
int g_remoteAlertCount = 0;

// First channel-table index in the 5 GHz band, or kChannelCount if this chip has no 5 GHz.
int band5Start() {
    for (int i = 0; i < kChannelCount; ++i) {
        if (kChannels[i] > 14) return i;
    }
    return kChannelCount;
}

static_assert(static_cast<int>(AlertKind::Deauth) == static_cast<int>(detect::Kind::Deauth) &&
                  static_cast<int>(AlertKind::BeaconFlood) == static_cast<int>(detect::Kind::BeaconFlood),
              "the alert kinds follow the detector's");
static_assert(kChannelCount <= detect::Detector::kMaxChannels, "more channels than the detector watches");

void macText(const uint8_t* m, char* buf, size_t size) {
    snprintf(buf, size, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

void appendToCard(const Alert& a) {
    if (!sdcard::mounted()) return;
    char path[48];
    snprintf(path, sizeof(path), "%s/alerts.csv", files::kFolder);
    if (!SD.exists(files::kFolder)) SD.mkdir(files::kFolder);
    const bool isNew = !SD.exists(path);
    File f = SD.open(path, FILE_APPEND);
    if (!f) return;
    if (isNew) f.print("time,kind,channel,mac,mac2,ssid,count\n");
    char when[24], mac[18], mac2[18];
    clock::format(when, sizeof(when));
    macText(a.mac, mac, sizeof(mac));
    macText(a.mac2, mac2, sizeof(mac2));
    f.printf("%s,%s,%u,%s,%s,\"%s\",%lu\n", when, alertName(a.kind), a.channel, mac, mac2, a.ssid,
             static_cast<unsigned long>(a.count));
    f.close();
}

void raise(Alert a) {
    a.at = millis();
    a.when = clock::valid() ? time(nullptr) : 0;
    g_alerts[g_alertHead] = a;
    g_alertHead = (g_alertHead + 1) % kMaxAlerts;
    if (g_alertCount < kMaxAlerts) ++g_alertCount;
    char text[128];
    describe(a, text, sizeof(text));
    MLOGW("monitor", "%s", text);
    appendToCard(a);
}

// The detector (lib/MantisCore, tested on the PC) tells; the monitor keeps and shows.
void onFinding(const detect::Finding& f, void*) {
    Alert a {};
    a.kind = static_cast<AlertKind>(f.kind);
    a.channel = f.channel;
    memcpy(a.mac, f.mac, 6);
    memcpy(a.mac2, f.mac2, 6);
    memcpy(a.ssid, f.ssid, sizeof(a.ssid));
    a.count = f.count;
    raise(a);
}

PsramBox<detect::Detector> g_detector;  // in PSRAM (core/psram.h), made in begin()

void handle(const Event& e) {
    if (e.subtype == kDeauth || e.subtype == kDisassoc) {
        g_detector->deauthFrame(channelIndex(e.channel), e.channel, e.src, e.dst);
    } else {
        g_detector->accessPoint(e.bssid, e.ssid, e.protectedNet, e.channel, millis());
    }
}

void tune(int idx) {
    g_index = idx;
    g_tuned.store(idx, std::memory_order_relaxed);
    esp_wifi_set_channel(kChannels[idx], WIFI_SECOND_CHAN_NONE);
    g_dwellStart = millis();
    g_dwellFrames = g_frames[idx].load(std::memory_order_relaxed);
}

void resetHistory() {
    g_histCount = 0;
    g_histHead = 0;
}

}  // namespace

// ---- public -----------------------------------------------------------------------------------

void clearRemote() {
    g_remoteRates = Rates{};
    g_remoteChanCount = 0;
    g_remoteAlertCount = 0;
    g_remoteEapol = 0;
}

void start() {
    if (g_running) return;
    if (c5::available()) {  // the Monitor runs on the C5; this board shows what it streams
        clearRemote();
        g_remote = true;
        g_running = true;
        c5::monitorStart(static_cast<uint8_t>(g_band));
        return;
    }
    wifiradio::claim(&stop);  // stops the Wi-Fi scanner if it had the radio
    if (g_events == nullptr) g_events = xQueueCreate(64, sizeof(Event));
    wifi_promiscuous_filter_t filter {};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_CTRL | WIFI_PROMIS_FILTER_MASK_DATA;
    esp_wifi_set_promiscuous_filter(&filter);
    wifi_promiscuous_filter_t ctrl {};
    ctrl.filter_mask = WIFI_PROMIS_CTRL_FILTER_MASK_ALL;
    esp_wifi_set_promiscuous_ctrl_filter(&ctrl);
    esp_wifi_set_promiscuous_rx_cb(&onFrame);
    esp_wifi_set_promiscuous(true);
    g_running = true;
    g_startedAt = millis();
    g_eapol = 0;
    g_detector->reset(g_startedAt);
    g_secondStart = g_startedAt;
    g_prev[0] = g_total;
    g_prev[1] = g_mgmt;
    g_prev[2] = g_ctrl;
    g_prev[3] = g_data;
    g_prev[4] = g_beacons;
    g_prev[5] = g_probes;
    g_prev[6] = g_deauths;
    resetHistory();
    tune(g_index);
    MLOGI("monitor", "started, %s", g_hopping ? "hopping" : "on one channel");
}

void stop() {
    if (!g_running) return;
    if (g_remote) {
        c5::monitorStop();
        g_remote = false;
        g_running = false;
        return;
    }
    capture::stop();
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_promiscuous_rx_cb(nullptr);
    g_running = false;
    wifiradio::release(&stop);
    MLOGI("monitor", "stopped");
}

bool running() { return g_running; }

void poll() {
    if (g_remote) return;  // the C5 runs the radio; our figures arrive over the link
    if (g_events != nullptr) {
        Event e;
        for (int i = 0; i < 32 && xQueueReceive(g_events, &e, 0) == pdTRUE; ++i) handle(e);
    }
    if (!g_running) return;
    const uint32_t now = millis();

    if (g_hopping && now - g_dwellStart >= kDwellMs) {
        const uint32_t elapsed = now - g_dwellStart;
        const uint32_t frames = g_frames[g_index].load(std::memory_order_relaxed) - g_dwellFrames;
        g_rate[g_index] = frames * 1000 / elapsed;
        g_detector->channelWatched(g_index, elapsed, now);
        tune(g_index + 1 >= g_bandHi ? g_bandLo : g_index + 1);  // hop only within the selected band
    }

    if (now - g_secondStart >= 1000) {
        const uint32_t elapsed = now - g_secondStart;
        const uint32_t cur[7] = {g_total, g_mgmt, g_ctrl, g_data, g_beacons, g_probes, g_deauths};
        uint32_t r[7];
        for (int i = 0; i < 7; ++i) {
            r[i] = (cur[i] - g_prev[i]) * 1000 / elapsed;
            g_prev[i] = cur[i];
        }
        g_rates = {r[0], r[1], r[2], r[3], r[4], r[5], r[6]};
        if (!g_hopping) {
            g_rate[g_index] = r[0];
            g_hist[g_histHead] = static_cast<uint16_t>(r[0] > 65535 ? 65535 : r[0]);
            g_histHead = (g_histHead + 1) % kHistory;
            if (g_histCount < kHistory) ++g_histCount;
            g_detector->channelWatched(g_index, elapsed, now);
        }
        g_secondStart = now;
    }
    g_detector->tick(now);
}

void hop() {
    g_hopping = true;
    resetHistory();
}

void band(int b) {
    if (b != 2) b = 1;
    g_band = b;
    if (c5::available()) {  // the C5 monitors the band - it has the 5 GHz channels this board may not
        clearRemote();  // drop the old band's mirrored figures so the graph never shows stale bars
        g_remote = true;
        g_running = true;
        c5::monitorStart(static_cast<uint8_t>(b));
        return;
    }
    const int s5 = band5Start();  // local (the C5, or an S3 with no C5): restrict the hop to the band
    if (b == 2 && s5 < kChannelCount) {
        g_bandLo = s5;
        g_bandHi = kChannelCount;
    } else {
        g_band = 1;
        g_bandLo = 0;
        g_bandHi = s5 < kChannelCount ? s5 : kChannelCount;
    }
    g_hopping = true;
    resetHistory();
    if (g_index < g_bandLo || g_index >= g_bandHi) {
        if (g_running) tune(g_bandLo);
        else g_index = g_bandLo;
    }
}

int currentBand() { return g_band; }

// ---- remote mode: the master mirrors what the C5 streams ----

void ingestStats(const Rates& r, uint8_t channel, uint32_t eapol, uint8_t bandNow) {
    g_remoteRates = r;
    g_remoteChannel = channel;
    g_remoteEapol = eapol;
    g_band = bandNow == 2 ? 2 : 1;
}

void ingestChannels(const uint8_t* channels, const uint16_t* rates, int count) {
    if (count > kMaxRemoteChannels) count = kMaxRemoteChannels;
    for (int i = 0; i < count; ++i) {
        g_remoteChannels[i] = channels[i];
        g_remoteChanRates[i] = rates[i];
    }
    g_remoteChanCount = count;
}

void ingestAlertsBegin() { g_remoteAlertCount = 0; }
void ingestAlert(const Alert& a) {
    if (g_remoteAlertCount < kMaxAlerts) g_remoteAlerts[g_remoteAlertCount++] = a;
}

void lock(uint8_t ch) {
    const int idx = channelIndex(ch);
    if (idx < 0) return;
    g_hopping = false;
    resetHistory();
    if (g_running) tune(idx);
    else g_index = idx;
}

bool hopping() { return g_remote ? true : g_hopping; }
uint8_t channel() { return g_remote ? g_remoteChannel : kChannels[g_index]; }
int channelCount() { return g_remote ? g_remoteChanCount : kChannelCount; }
uint8_t channelAt(int index) { return g_remote ? g_remoteChannels[index] : kChannels[index]; }

int channelIndex(uint8_t ch) {
    if (g_remote) {
        for (int i = 0; i < g_remoteChanCount; ++i)
            if (g_remoteChannels[i] == ch) return i;
        return -1;
    }
    for (int i = 0; i < kChannelCount; ++i) {
        if (kChannels[i] == ch) return i;
    }
    return -1;
}

uint32_t channelRate(int index) { return g_remote ? g_remoteChanRates[index] : g_rate[index]; }
Rates rates() { return g_remote ? g_remoteRates : g_rates; }
uint32_t eapolCount() { return g_remote ? g_remoteEapol : g_eapol.load(); }

int history(uint16_t* out, int max) {
    const int n = g_histCount < max ? g_histCount : max;
    const int first = (g_histHead - g_histCount + kHistory) % kHistory + (g_histCount - n);
    for (int i = 0; i < n; ++i) out[i] = g_hist[(first + i) % kHistory];
    return n;
}

int alertCount() { return g_remote ? g_remoteAlertCount : g_alertCount; }

const Alert& alert(int index) {
    if (g_remote) return g_remoteAlerts[index];  // the C5 streams them newest-first
    return g_alerts[(g_alertHead - 1 - index + kMaxAlerts) % kMaxAlerts];
}

const char* alertName(AlertKind kind) {
    switch (kind) {
        case AlertKind::Deauth: return "Deauth flood";
        case AlertKind::EvilTwin: return "Evil twin";
        case AlertKind::Karma: return "Karma AP";
        case AlertKind::BeaconFlood: return "Beacon flood";
    }
    return "?";
}

void describe(const Alert& a, char* buf, size_t size) {
    char mac[18], mac2[18];
    macText(a.mac, mac, sizeof(mac));
    macText(a.mac2, mac2, sizeof(mac2));
    const bool everyone = memcmp(a.mac2, "\xFF\xFF\xFF\xFF\xFF\xFF", 6) == 0;
    switch (a.kind) {
        case AlertKind::Deauth:
            snprintf(buf, size, "Deauth flood on channel %u: %lu frames/s from %s to %s", a.channel,
                     static_cast<unsigned long>(a.count), mac, everyone ? "everyone" : mac2);
            break;
        case AlertKind::EvilTwin:
            snprintf(buf, size, "Evil twin? \"%s\" is open at %s and protected at %s, channel %u", a.ssid, mac,
                     mac2, a.channel);
            break;
        case AlertKind::Karma:
            snprintf(buf, size, "Karma AP? %s answers as %lu different networks (last \"%s\"), channel %u", mac,
                     static_cast<unsigned long>(a.count), a.ssid, a.channel);
            break;
        case AlertKind::BeaconFlood:
            snprintf(buf, size, "Beacon flood: %lu new access points in 10 s", static_cast<unsigned long>(a.count));
            break;
    }
}

void clearAlerts() {
    g_alertCount = 0;
    g_alertHead = 0;
    g_remoteAlertCount = 0;  // in remote mode the screen reads this mirror, not the local list
}

}  // namespace monitor

// ---- console ----------------------------------------------------------------------------------

namespace {

void printStatus(Output& out) {
    if (!monitor::running()) {
        out.println("  stopped: 'monitor start' hops over the channels, 'monitor start 6' stays on one");
    } else if (monitor::hopping()) {
        out.printf("  hopping over %d channels, %lu ms each, now on %u\r\n", monitor::channelCount(),
                   static_cast<unsigned long>(monitor::kDwellMs), monitor::channel());
    } else {
        out.printf("  on channel %u\r\n", monitor::channel());
    }
    if (monitor::running()) {
        const monitor::Rates r = monitor::rates();
        out.printf("  frames/s  total %lu  management %lu  control %lu  data %lu\r\n",
                   static_cast<unsigned long>(r.total), static_cast<unsigned long>(r.mgmt),
                   static_cast<unsigned long>(r.ctrl), static_cast<unsigned long>(r.data));
        out.printf("            beacons %lu  probe requests %lu  deauth %lu\r\n", static_cast<unsigned long>(r.beacons),
                   static_cast<unsigned long>(r.probes), static_cast<unsigned long>(r.deauths));
        if (monitor::eapolCount() > 0) {
            out.printf("  %lu WPA handshake frames (EAPOL) seen\r\n", static_cast<unsigned long>(monitor::eapolCount()));
        }
        for (int start = 0; start < monitor::channelCount(); start += 13) {
            out.print("  ch  ");
            for (int i = start; i < start + 13 && i < monitor::channelCount(); ++i) out.printf("%5u", monitor::channelAt(i));
            out.print("\r\n  /s  ");
            for (int i = start; i < start + 13 && i < monitor::channelCount(); ++i) {
                out.printf("%5lu", static_cast<unsigned long>(monitor::channelRate(i)));
            }
            out.println("");
        }
    }
    out.printf("  %d alert%s", monitor::alertCount(), monitor::alertCount() == 1 ? "" : "s");
    if (monitor::alertCount() > 0) out.print(": 'monitor alerts' lists them");
    out.println("");
    if (capture::running()) {
        out.printf("  capturing to %s: %lu frames, %lu KB, %lu dropped\r\n", capture::path(),
                   static_cast<unsigned long>(capture::packets()), static_cast<unsigned long>(capture::bytes() / 1024),
                   static_cast<unsigned long>(capture::dropped()));
    }
}

void printAlerts(Output& out) {
    if (monitor::alertCount() == 0) {
        out.println("  no alerts");
        return;
    }
    char text[128], when[24];
    for (int i = 0; i < monitor::alertCount(); ++i) {
        const monitor::Alert& a = monitor::alert(i);
        if (a.when != 0) {
            struct tm t;
            localtime_r(&a.when, &t);
            strftime(when, sizeof(when), "%H:%M:%S", &t);
        } else {
            snprintf(when, sizeof(when), "+%lus", static_cast<unsigned long>(a.at / 1000));
        }
        monitor::describe(a, text, sizeof(text));
        out.printf("  %s  %s\r\n", when, text);
    }
}

// Starts on a channel if one is given, hopping otherwise.
void startMonitor(int argc, const char* const argv[], int argIndex) {
    if (argc > argIndex) {
        monitor::lock(static_cast<uint8_t>(atoi(argv[argIndex])));
    } else {
        monitor::hop();
    }
    monitor::start();
}

void cmdMonitor(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printStatus(out);
        return;
    }
    const char* sub = argv[1];
    if (equalsIgnoreCase(sub, "start")) {
        if (argc > 2 && monitor::channelIndex(static_cast<uint8_t>(atoi(argv[2]))) < 0) {
            out.println("  not a channel of this board");
            return;
        }
        startMonitor(argc, argv, 2);
        printStatus(out);
    } else if (equalsIgnoreCase(sub, "stop")) {
        monitor::stop();
        out.println("  stopped");
    } else if (equalsIgnoreCase(sub, "hop")) {
        monitor::hop();
        printStatus(out);
    } else if (equalsIgnoreCase(sub, "band") && argc > 2) {
        monitor::band(atoi(argv[2]));       // 1 = 2.4 GHz, 2 = 5 GHz (the two-band Monitor, on the C5)
        if (!monitor::running()) monitor::start();
        printStatus(out);
    } else if (equalsIgnoreCase(sub, "channel") && argc > 2) {
        if (monitor::channelIndex(static_cast<uint8_t>(atoi(argv[2]))) < 0) {
            out.println("  not a channel of this board");
            return;
        }
        monitor::lock(static_cast<uint8_t>(atoi(argv[2])));
        printStatus(out);
    } else if (equalsIgnoreCase(sub, "alerts")) {
        printAlerts(out);
    } else if (equalsIgnoreCase(sub, "clear")) {
        monitor::clearAlerts();
        out.println("  alerts cleared");
    } else {
        out.println("usage: monitor [start [channel] | stop | hop | band <1|2> | channel <n> | alerts | clear]");
    }
}

void cmdCapture(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        if (capture::running()) {
            out.printf("  capturing to %s: %lu frames, %lu KB, %lu dropped\r\n", capture::path(),
                       static_cast<unsigned long>(capture::packets()), static_cast<unsigned long>(capture::bytes() / 1024),
                       static_cast<unsigned long>(capture::dropped()));
        } else {
            out.printf("  not capturing; %u bytes kept of each frame\r\n", capture::snap());
        }
        return;
    }
    const char* sub = argv[1];
    if (equalsIgnoreCase(sub, "start")) {
        if (argc > 2) {
            if (monitor::channelIndex(static_cast<uint8_t>(atoi(argv[2]))) < 0) {
                out.println("  not a channel of this board");
                return;
            }
            monitor::lock(static_cast<uint8_t>(atoi(argv[2])));
        }
        char path[64];
        if (capture::start(path, sizeof(path))) {
            out.printf("  capturing to %s ('capture stop' to end)\r\n", path);
        } else {
            out.println("  cannot capture: no SD card mounted, or no memory for the buffer");
        }
    } else if (equalsIgnoreCase(sub, "stop")) {
        const bool was = capture::running();
        capture::stop();
        if (was) {
            out.printf("  saved %s: %lu frames, %lu KB, %lu dropped\r\n", capture::path(),
                       static_cast<unsigned long>(capture::packets()), static_cast<unsigned long>(capture::bytes() / 1024),
                       static_cast<unsigned long>(capture::dropped()));
        } else {
            out.println("  not capturing");
        }
    } else if (equalsIgnoreCase(sub, "snap") && argc > 2) {
        capture::setSnap(static_cast<uint16_t>(atoi(argv[2])));
        out.printf("  %u bytes kept of each frame\r\n", capture::snap());
    } else {
        out.println("usage: capture [start [channel] | stop | snap <bytes>]");
    }
}

class MonitorTool : public Tool {
public:
    const char* id() const override { return "monitor"; }
    const char* title() const override { return "Packet monitor"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        monitor::g_alerts.data();  // the table in PSRAM, before any other task can touch it
        monitor::g_remoteAlerts.data();  // the table in PSRAM, before any other task can touch it
        monitor::g_detector.emplace(monitor::onFinding, nullptr);  // in PSRAM
        commands.add({"monitor", "[start [channel] | stop | hop | band <1|2> | channel <n> | alerts | clear]",
                      "Wi-Fi packet monitor and attack detection (receive only)", cmdMonitor, this});
        commands.add({"capture", "[start [channel] | stop | snap <bytes>]",
                      "Capture Wi-Fi frames to the SD card, PCAP for Wireshark", cmdCapture, this});
    }
    void loop() override { monitor::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::MonitorTool;
MANTIS_TOOL(MonitorTool)
