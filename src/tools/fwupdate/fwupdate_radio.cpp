// Mantis - tool "update": the radio board's side (the C5). See fwupdate.h and mantis_otalink.h.
//
// The C5 answers the S3 over the link. Since 0.1.7 it is the device's way to smartilab.it for the update,
// over its Wi-Fi (2.4 or 5 GHz) or its cable: the S3 checks the tickets and decides, the C5 fetches. Its
// own app goes straight into its free slot (Fetch); the S3's is held in PSRAM (Get) and taken by the S3 over
// the link, at the fast speed the two agree for it (Speed), in bursts of pieces each carrying its CRC-32
// (Pull). Nothing is set to start until both apps are written and checked: then the S3 sets the C5's to
// start (Commit), sees it come back, and sets its own. The C5 keeps its new app when the S3, running its
// own new one with it, says so (Keep), or gives it up (Revert); see fwupdate.cpp.
//
// For an S3 older than 0.1.7 the frozen operations stay: the C5 takes its app piece by piece from the S3
// (Begin/Data/Finish, each piece acknowledged before the next comes; written on the link's own loop), and
// carries the S3's TLS over a TCP connection on its cable (TcpOpen/TcpSend/TcpData). The jobs run on a task
// of their own, so the link keeps answering meanwhile.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab

// Only on the boards without a display: the radio board. The S3 never plays this part.
#if !(defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY)

#include <Arduino.h>
#include <NetworkClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstring>

#include "core/log.h"
#include "mantis_otalink.h"
#include "mantis_version.h"
#include "net/https.h"
#include "tools/ethernet/ethernet.h"
#include "tools/fwupdate/fwupdate_internal.h"
#include "tools/link/link.h"
#include "tools/netscan/netscan.h"

namespace mantis::fwupdate::detail {

namespace ol = mantis::otalink;

namespace {

constexpr uint32_t kAckWaitMs = 1500;  // a TcpData piece is sent again if the S3 has not taken it by then
constexpr int kAckTries = 10;
constexpr uint32_t kConnectMs = 15000;
constexpr uint8_t kMaxBurst = 16;          // pieces per Pull, at most: the S3's receive buffer holds them all
constexpr uint32_t kMaxPattern = 4u << 20;  // the link test, at most
// What the S3's requests took (the network, the memory) is let go if the S3 falls silent in the middle of
// a job (it restarted): after this long with no frame of the update.
constexpr uint32_t kIdleLeaveMs = 300000;
constexpr const char* kPrefs = "update";

// One writer: on the link's loop (Begin/Data/Finish), or on the job's task (Fetch).
Writer g_w;
uint32_t g_restartAt = 0;  // restart at this time (0 = no)
bool g_revert = false;     // and give up the running app (Revert)

// The job task: one at a time.
volatile bool g_job = false;
uint8_t g_jobOp = 0;
char g_host[64];
uint16_t g_port = 0;

// The requests: the network (0 = the Wi-Fi network of WifiCreds, 1 = the wired Ethernet), the address,
// the size (Fetch: the app's; Get: at most this) and the SHA-256 expected.
uint8_t g_via = 0;
uint32_t g_size = 0;
uint8_t g_sha[32];
bool g_checkSha = false;
char g_url[220];
char g_json[200];  // Post
char g_ssid[33] = "";
char g_wifiPass[65] = "";
char g_joinedSsid[33] = "";  // the Wi-Fi network joined for the requests ("" = none)
bool g_ethByUs = false;      // the wired network was brought up for the requests
volatile uint8_t g_dropReason = 0;

// Get / Pattern: the body held for the S3 to Pull, in PSRAM.
uint8_t* g_hold = nullptr;
uint32_t g_holdLen = 0;

bool g_awaitKeep = false;  // the running app came by Commit: the S3 keeps it (Keep)

// The outcome of a Fetch, Get or Post, kept for Again: a master writing its flash loses what arrives on
// the link meanwhile, its last word included.
struct Outcome {
    uint8_t code;
    uint32_t value;
    char msg[56];
};
struct Kept {
    bool valid;
    Outcome o;
};
Kept g_kept[3];  // Fetch, Get, Post

int keptIndex(uint8_t op) { return op == ol::Fetch ? 0 : op == ol::Get ? 1 : op == ol::Post ? 2 : -1; }

Outcome outcome(uint8_t code, uint32_t value = 0, const char* msg = "") {
    Outcome o{code, value, ""};
    snprintf(o.msg, sizeof(o.msg), "%s", msg);
    return o;
}
uint32_t g_lastOta = 0;    // when the last frame of the update arrived

// The connection's state, between the link's loop (handler) and the task.
volatile bool g_tcpOpen = false;     // connected: TcpSend is taken
volatile bool g_closeAsked = false;  // TcpClose came
volatile uint32_t g_tcpAckNext = 0;  // the S3 has the received bytes up to here
uint8_t g_txBuf[ol::kMaxChunk];      // a TcpSend piece waiting for the task to write it
volatile size_t g_txLen = 0;
volatile bool g_txReady = false;
volatile uint32_t g_txNext = 0;      // bytes written to the connection so far

void send(const uint8_t* p, size_t n) { linkota::send(p, static_cast<uint8_t>(n)); }

void sendStatus(uint8_t forOp, uint8_t code, uint32_t value = 0, const char* msg = "") {
    uint8_t p[64];
    p[0] = ol::Status;
    p[1] = forOp;
    p[2] = code;
    ol::put32(p + 3, value);
    const size_t m = strnlen(msg, sizeof(p) - 8);
    memcpy(p + 7, msg, m);
    p[7 + m] = '\0';
    send(p, 8 + m);
}

void sendAck(uint8_t code, uint32_t next) {
    uint8_t p[6] = {ol::Ack, code};
    ol::put32(p + 2, next);
    send(p, sizeof(p));
}

void sendTcpEnd(uint8_t code, uint32_t total) {
    uint8_t p[6] = {ol::TcpEnd, code};
    ol::put32(p + 2, total);
    send(p, sizeof(p));
}

void sendInfo() {
    uint8_t p[160];
    size_t n = 0;
    p[n++] = ol::Info;
    p[n++] = ol::kProto;
    const esp_partition_t* slot = freeSlot();
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
    if (running) esp_ota_get_state_partition(running, &st);
    p[n++] = slot ? 1 : 0;
    p[n++] = st == ESP_OTA_IMG_PENDING_VERIFY ? 1 : 0;
    p[n++] = running == nullptr ? 255
             : running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0 ? 0
             : running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1 ? 1
                                                                   : 255;
    ol::put32(p + n, slot ? slot->size : 0);
    n += 4;
    if (!ownTableSha(p + n)) memset(p + n, 0, 32);
    n += 32;
    for (const char* s : {MANTIS_VERSION_FULL, ownBoard(), ownChip()}) {
        const size_t m = strnlen(s, 40);
        memcpy(p + n, s, m);
        n += m;
        p[n++] = '\0';
    }
    send(p, n);
}

void sendCaps() {
    uint8_t p[5] = {ol::CapsInfo};
    ol::put32(p + 1, ol::kCapNet);
    send(p, sizeof(p));
}

void sendProgress(uint32_t done, uint32_t total) {
    uint8_t p[9] = {ol::FetchProgress};
    ol::put32(p + 1, done);
    ol::put32(p + 5, total);
    send(p, sizeof(p));
}

void sendNet() {
    const ethernet::Link& l = ethernet::link();
    uint8_t p[7] = {ol::Net, static_cast<uint8_t>(l.linkUp ? 1 : 0), static_cast<uint8_t>(l.hasIp ? 1 : 0)};
    memcpy(p + 3, l.ip, 4);
    send(p, sizeof(p));
}

void setAwaitKeep(bool on) {
    g_awaitKeep = on;
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putBool("awaitkeep", on);
        p.end();
    }
}

void onStaDisconnected(arduino_event_id_t, arduino_event_info_t info) {
    g_dropReason = info.wifi_sta_disconnected.reason;
}

// Why the Wi-Fi network could not be joined, in words the user can act on.
const char* dropText(uint8_t reason) {
    switch (reason) {
        case WIFI_REASON_NO_AP_FOUND:
        case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
            return "Network not found (out of range?)";
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_AUTH_EXPIRE:
        case WIFI_REASON_802_1X_AUTH_FAILED:
            return "Wrong password";
        default:
            return "It did not connect";
    }
}

// The wired network, up with an address (DHCP takes a few seconds the first time).
bool netUp() {
    if (ethernet::started()) ethernet::refresh();
    if (ethernet::started() && ethernet::link().hasIp) return true;
    char st[48];
    ethernet::up(st, sizeof(st));
    MLOGI("update", "wired network: %s", st);
    return ethernet::link().hasIp;
}

// The network of a request: the wired one, or the Wi-Fi network of WifiCreds, joined once and kept until
// Leave. Ok, or the code to answer with; `why` and `value` (cable: 1 = plugged in, no address) say more.
uint8_t netFor(uint8_t via, char* why, size_t whyCap, uint32_t* value) {
    *value = 0;
    if (via == 1) {
        const bool was = ethernet::started();
        if (netUp()) {
            if (!was) g_ethByUs = true;
            return ol::Ok;
        }
        *value = ethernet::link().linkUp ? 1 : 0;
        snprintf(why, whyCap, "%s", *value ? "the wired network gave no address" : "no cable on the C5's Ethernet");
        if (!was && !g_ethByUs) ethernet::down();  // as it was: the cable is off when the update does not use it
        return ol::NetDown;
    }
    if (g_joinedSsid[0] != '\0' && netscan::joined() && strcmp(g_joinedSsid, g_ssid) == 0) return ol::Ok;
    if (g_joinedSsid[0] != '\0') {
        netscan::leave();
        g_joinedSsid[0] = '\0';
    }
    if (g_ssid[0] == '\0') {
        snprintf(why, whyCap, "no Wi-Fi network given");
        return ol::WifiFailed;
    }
    g_dropReason = 0;
    char st[48];
    if (!netscan::join(g_ssid, g_wifiPass, st, sizeof(st))) {
        snprintf(why, whyCap, "%s", dropText(g_dropReason));
        return ol::WifiFailed;
    }
    snprintf(g_joinedSsid, sizeof(g_joinedSsid), "%s", g_ssid);
    return ol::Ok;
}

void dropHold() {
    if (g_hold != nullptr) heap_caps_free(g_hold);
    g_hold = nullptr;
    g_holdLen = 0;
}

// Leave: the body held, the Wi-Fi network joined and the cable brought up for the S3's requests.
void doLeave() {
    dropHold();
    if (g_joinedSsid[0] != '\0') {
        netscan::leave();
        g_joinedSsid[0] = '\0';
    }
    if (g_ethByUs) {
        ethernet::down();
        g_ethByUs = false;
    }
    memset(g_wifiPass, 0, sizeof(g_wifiPass));
}

// How a connection ended: the S3 closed it, or the other end did (or it broke).
struct TcpOutcome {
    bool opened;
    bool closedByS3;
    uint8_t code;
    uint32_t total;
};

// The connection: what arrives goes to the S3 a piece at a time, each sent until the S3 has it; what the
// S3 sends (TcpSend, queued by the handler) is written here, on the same task, then acknowledged.
TcpOutcome runTcp() {
    TcpOutcome o{};
    if (!netUp()) {
        sendStatus(ol::TcpOpen, ol::NetDown, 0, "no wired network");
        return o;
    }
    NetworkClient c;
    if (c.connect(g_host, g_port, kConnectMs) != 1) {
        sendStatus(ol::TcpOpen, ol::ConnectFailed, 0, "cannot reach the host");
        return o;
    }
    o.opened = true;
    c.setNoDelay(true);
    g_tcpAckNext = 0;
    g_txNext = 0;
    g_txReady = false;
    g_closeAsked = false;
    g_tcpOpen = true;
    sendStatus(ol::TcpOpen, ol::Ok);

    uint8_t stage[ol::kMaxChunk];
    size_t staged = 0;    // bytes read from the connection, not yet taken by the S3
    size_t inFlight = 0;  // of those, the piece sent and waiting for its TcpAck
    uint32_t rxOff = 0;   // bytes the S3 has taken
    uint32_t sentAt = 0;
    int tries = 0;
    uint8_t endCode = ol::Ok;
    while (!g_closeAsked) {
        if (g_txReady) {
            const bool ok = c.write(g_txBuf, g_txLen) == g_txLen;
            if (ok) g_txNext = g_txNext + static_cast<uint32_t>(g_txLen);
            g_txReady = false;
            sendAck(ok ? ol::Ok : ol::NetError, g_txNext);
            if (!ok) {
                endCode = ol::NetError;
                break;
            }
        }
        if (inFlight == 0) {
            if (staged == 0 && c.available() > 0) {
                const int r = c.read(stage, sizeof(stage));
                if (r > 0) staged = static_cast<size_t>(r);
            }
            if (staged > 0) {
                inFlight = ol::fitStuffed(stage, staged, ol::kMaxChunk);
                uint8_t p[5 + ol::kMaxChunk];
                p[0] = ol::TcpData;
                ol::put32(p + 1, rxOff);
                memcpy(p + 5, stage, inFlight);
                send(p, 5 + inFlight);
                sentAt = millis();
                tries = 1;
            }
        } else if (g_tcpAckNext >= rxOff + inFlight) {
            rxOff += static_cast<uint32_t>(inFlight);
            memmove(stage, stage + inFlight, staged - inFlight);
            staged -= inFlight;
            inFlight = 0;
            continue;
        } else if (millis() - sentAt > kAckWaitMs) {
            if (tries >= kAckTries) {
                endCode = ol::NetError;
                break;
            }
            uint8_t p[5 + ol::kMaxChunk];
            p[0] = ol::TcpData;
            ol::put32(p + 1, rxOff);
            memcpy(p + 5, stage, inFlight);
            send(p, 5 + inFlight);
            sentAt = millis();
            ++tries;
        }
        // The other end closed and everything it sent has reached the S3.
        if (inFlight == 0 && staged == 0 && !c.connected() && c.available() == 0) break;
        vTaskDelay(1);
    }
    g_tcpOpen = false;
    c.stop();
    o.closedByS3 = g_closeAsked;
    o.code = endCode;
    o.total = rxOff;
    return o;
}

// A download's progress to the S3, about four times a second.
struct Progress {
    uint32_t at;
};
void progressTick(Progress& pr, uint32_t done, uint32_t total) {
    if (millis() - pr.at >= 250) {
        pr.at = millis();
        sendProgress(done, total);
    }
}

// Fetch: the network, then the HTTPS download written straight into the free slot as it arrives, checked
// at the end against the size and SHA-256 that came from the signed ticket. Staged: Commit sets it to
// start. Answers Status(Fetch).
Outcome runFetch() {
    char why[56] = "";
    uint32_t value = 0;
    const uint8_t net = netFor(g_via, why, sizeof(why), &value);
    if (net != ol::Ok) return outcome(net, value, why);
    uint8_t code = writerBegin(g_w, g_size, g_sha);
    if (code != ol::Ok) return outcome(code, 0, "cannot open the free slot");
    sendProgress(0, g_size);
    Progress pr{millis()};
    const https::Result r = https::get(
        https::socketTransport(), g_url,
        [](const uint8_t* d, size_t n, void* ctx) {
            if (writerWrite(g_w, d, n) != ol::Ok) return false;
            progressTick(*static_cast<Progress*>(ctx), g_w.written, g_w.size);
            return true;
        },
        &pr, g_size);
    if (!r.ok) {
        writerAbort(g_w);
        MLOGW("update", "fetch failed: %s", r.error);
        return outcome(ol::DownloadFailed, r.status > 0 ? static_cast<uint32_t>(r.status) : 0, r.error);
    }
    sendProgress(g_w.written, g_w.size);
    code = writerEnd(g_w, false);
    MLOGI("update", "fetched %lu bytes: %u", static_cast<unsigned long>(g_w.written), code);
    return outcome(code, g_w.written, code == ol::Ok ? "" : "the app does not check out");
}

// Get: the network, then the body into PSRAM, held for the S3 to Pull; with a SHA-256 given, checked
// against it and the size before the S3 is told. Answers Status(Get): the length, or the HTTP status.
Outcome runGet() {
    char why[56] = "";
    uint32_t value = 0;
    const uint8_t net = netFor(g_via, why, sizeof(why), &value);
    if (net != ol::Ok) return outcome(net, value, why);
    dropHold();
    g_hold = static_cast<uint8_t*>(heap_caps_malloc(g_size + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (g_hold == nullptr) return outcome(ol::DownloadFailed, 0, "no memory for the download");
    sendProgress(0, g_size);
    Progress pr{millis()};
    const https::Result r = https::get(
        https::socketTransport(), g_url,
        [](const uint8_t* d, size_t n, void* ctx) {
            if (g_holdLen + n > g_size) return false;
            memcpy(g_hold + g_holdLen, d, n);
            g_holdLen += static_cast<uint32_t>(n);
            progressTick(*static_cast<Progress*>(ctx), g_holdLen, g_size);
            return true;
        },
        &pr, g_size);
    if (!r.ok) {
        dropHold();
        MLOGW("update", "get failed: %s", r.error);
        return outcome(ol::DownloadFailed, r.status > 0 ? static_cast<uint32_t>(r.status) : 0, r.error);
    }
    sendProgress(g_holdLen, g_size);
    if (g_checkSha) {
        uint8_t got[32];
        mbedtls_sha256(g_hold, g_holdLen, got, 0);
        if (g_holdLen != g_size || memcmp(got, g_sha, 32) != 0) {
            MLOGW("update", "the download is not the one in the ticket (%lu of %lu bytes)",
                  static_cast<unsigned long>(g_holdLen), static_cast<unsigned long>(g_size));
            dropHold();
            return outcome(ol::HashMismatch, 0, "the download does not match the ticket");
        }
    }
    MLOGI("update", "holding %lu bytes for the S3", static_cast<unsigned long>(g_holdLen));
    return outcome(ol::Ok, g_holdLen);
}

// Post: the network, then the JSON. Answers Status(Post) with the HTTP status.
Outcome runPost() {
    char why[56] = "";
    uint32_t value = 0;
    const uint8_t net = netFor(g_via, why, sizeof(why), &value);
    if (net != ol::Ok) return outcome(net, value, why);
    const https::Result r = https::postJson(https::socketTransport(), g_url, g_json);
    return outcome(r.ok ? ol::Ok : ol::DownloadFailed, r.status > 0 ? static_cast<uint32_t>(r.status) : 0, r.error);
}

// A burst of the body held, from `off`: up to `count` pieces back to back, each with its CRC-32; one with no
// bytes says the end.
void servePull(uint32_t off, uint8_t count) {
    uint8_t p[9 + ol::kMaxChunk];
    p[0] = ol::PullData;
    if (g_job || g_hold == nullptr) return;  // nothing held (yet): the S3 asks again
    if (count > kMaxBurst) count = kMaxBurst;
    if (count == 0) count = 1;
    for (uint8_t i = 0; i < count; ++i) {
        size_t n = 0;
        if (off < g_holdLen) n = ol::fitStuffed(g_hold + off, g_holdLen - off, ol::kMaxChunk);
        ol::put32(p + 1, off);
        ol::put32(p + 5, ol::crc32(g_hold + off, n));
        memcpy(p + 9, g_hold + off, n);
        send(p, 9 + n);
        if (n == 0) return;
        off += static_cast<uint32_t>(n);
    }
}

// The job is marked done before its last word goes out, so the S3 can start the next one at once.
void jobTask(void*) {
    if (g_jobOp == ol::NetUp) {
        netUp();
        g_job = false;
        sendNet();
    } else if (g_jobOp == ol::Fetch || g_jobOp == ol::Get || g_jobOp == ol::Post) {
        const uint8_t op = g_jobOp;
        const Outcome o = op == ol::Fetch ? runFetch() : op == ol::Get ? runGet() : runPost();
        g_kept[keptIndex(op)] = Kept{true, o};  // kept before the job is marked done: Again never misses it
        g_job = false;
        sendStatus(op, o.code, o.value, o.msg);
    } else {
        const TcpOutcome o = runTcp();
        g_job = false;
        if (o.opened && o.closedByS3) sendStatus(ol::TcpClose, ol::Ok);
        else if (o.opened) sendTcpEnd(o.code, o.total);
    }
    vTaskDelete(nullptr);
}

// A string from p[i..len), up to its NUL; i moves past the NUL. Cut to fit `cap`.
void takeString(const uint8_t* p, size_t len, size_t& i, char* out, size_t cap) {
    size_t k = 0;
    while (i < len && p[i] != 0) {
        if (k + 1 < cap) out[k++] = static_cast<char>(p[i]);
        ++i;
    }
    out[k] = '\0';
    ++i;
}

void startJob(uint8_t op, const uint8_t* p, uint8_t len) {
    // A new job of its kind: the outcome of the previous one goes, whether this one starts or is refused.
    if (keptIndex(op) >= 0) g_kept[keptIndex(op)].valid = false;
    if (g_job || g_w.open) {
        sendStatus(op, ol::Busy, 0, "busy");
        return;
    }
    if (op == ol::TcpOpen) {
        const size_t hl = len > 3 ? len - 3 : 0;
        if (hl == 0 || hl >= sizeof(g_host)) {
            sendStatus(op, ol::BadArgs, 0, "bad host");
            return;
        }
        g_port = static_cast<uint16_t>(p[1] | (p[2] << 8));
        memcpy(g_host, p + 3, hl);
        g_host[hl] = '\0';
        g_host[strnlen(g_host, hl)] = '\0';  // the NUL the S3 put at the end, if any
    }
    if (op == ol::Fetch || op == ol::Get) {  // via(1) size(4) sha256(32) url NUL
        if (len < 40) {
            sendStatus(op, ol::BadArgs, 0, "bad request");
            return;
        }
        g_via = p[1];
        g_size = ol::get32(p + 2);
        memcpy(g_sha, p + 6, 32);
        g_checkSha = false;
        for (int i = 0; i < 32; ++i) g_checkSha = g_checkSha || g_sha[i] != 0;
        size_t i = 38;
        takeString(p, len, i, g_url, sizeof(g_url));
        if (g_size == 0 || g_size > (8u << 20) || g_url[0] == '\0') {
            sendStatus(op, ol::BadArgs, 0, "bad request");
            return;
        }
    }
    if (op == ol::Post) {  // via(1) url NUL json NUL
        if (len < 3) {
            sendStatus(op, ol::BadArgs, 0, "bad request");
            return;
        }
        g_via = p[1];
        size_t i = 2;
        takeString(p, len, i, g_url, sizeof(g_url));
        takeString(p, len, i, g_json, sizeof(g_json));
    }
    g_jobOp = op;
    g_job = true;
    // TLS and the HTTP client want a larger stack than a TCP relay.
    const bool tls = op == ol::Fetch || op == ol::Get || op == ol::Post;
    if (xTaskCreate(jobTask, "update", tls ? 12288 : 6144, nullptr, 1, nullptr) != pdPASS) {
        g_job = false;
        sendStatus(op, ol::Busy, 0, "no memory for the task");
    }
}

void onFrame(const uint8_t* p, uint8_t len) {
    const uint8_t op = p[0];
    g_lastOta = millis();
    switch (op) {
        case ol::Hello:
            sendInfo();
            break;
        case ol::Begin: {
            if (g_job) {
                sendStatus(op, ol::Busy);
                break;
            }
            if (len < 37) {
                sendStatus(op, ol::BadArgs);
                break;
            }
            const uint8_t code = writerBegin(g_w, ol::get32(p + 1), p + 5);
            sendStatus(op, code, g_w.part ? g_w.part->size : 0);
            break;
        }
        case ol::Data: {
            if (len < 6) break;
            const uint32_t off = ol::get32(p + 1);
            if (!g_w.open) {
                sendAck(ol::NotStarted, 0);
            } else if (off != g_w.written) {
                // An earlier piece again (our Ack was lost): say where we are. A later one cannot be.
                sendAck(off < g_w.written ? ol::Ok : ol::BadOffset, g_w.written);
            } else {
                sendAck(writerWrite(g_w, p + 5, len - 5), g_w.written);
            }
            break;
        }
        case ol::Finish: {
            const uint8_t code =
                g_w.open ? writerEnd(g_w) : static_cast<uint8_t>(g_w.ready ? ol::Ok : ol::NotStarted);
            sendStatus(op, code);
            if (code == ol::Ok) {
                // An S3 older than 0.1.7 sent it: it expects the new app kept once the link is up.
                setAwaitKeep(false);
                g_restartAt = millis() + 600;  // after the Status is out
                if (g_restartAt == 0) g_restartAt = 1;
            }
            break;
        }
        case ol::Abort:
            writerAbort(g_w);
            g_w.ready = false;
            g_w.staged = false;
            sendStatus(op, ol::Ok);
            break;
        case ol::NetUp:
        case ol::TcpOpen:
        case ol::Fetch:
        case ol::Get:
        case ol::Post:
            startJob(op, p, len);
            break;
        case ol::Caps:
            sendCaps();
            break;
        case ol::WifiCreds: {  // ssid NUL pass NUL
            size_t i = 1;
            takeString(p, len, i, g_ssid, sizeof(g_ssid));
            takeString(p, len, i, g_wifiPass, sizeof(g_wifiPass));
            sendStatus(op, g_ssid[0] ? ol::Ok : ol::BadArgs);
            break;
        }
        case ol::Pull:
            if (len >= 6) servePull(ol::get32(p + 1), p[5]);
            break;
        case ol::Leave:
            if (g_job) {
                sendStatus(op, ol::Busy, 0, "busy");
                break;
            }
            doLeave();
            sendStatus(op, ol::Ok);
            break;
        case ol::Commit: {
            if (g_job) {
                sendStatus(op, ol::Busy, 0, "busy");
                break;
            }
            if (!g_w.staged) {
                sendStatus(op, ol::NotStarted, 0, "no app written");
                break;
            }
            const uint8_t code = writerCommit(g_w);
            if (code == ol::Ok) setAwaitKeep(true);  // before the restart: the new app reads it
            sendStatus(op, code);
            if (code == ol::Ok) {
                MLOGI("update", "the new app starts now; kept when the S3 says so");
                g_restartAt = millis() + 600;
                if (g_restartAt == 0) g_restartAt = 1;
            }
            break;
        }
        case ol::Keep: {
            const bool pending = runningPending();
            if (pending) {
                esp_ota_mark_app_valid_cancel_rollback();
                MLOGI("update", "the new app %s is kept (the S3 said so)", MANTIS_VERSION_FULL);
            }
            if (g_awaitKeep) setAwaitKeep(false);
            sendStatus(op, ol::Ok, pending ? 1 : 0);
            break;
        }
        case ol::Revert:
            if (!runningPending()) {
                sendStatus(op, ol::NotStarted, 0, "the running app is kept");
            } else {
                // The mark stays (the next start clears it, see radioBegin) and g_revert holds the keeping off
                // until the restart: kept in the 600 ms before it, the app would survive the restart.
                sendStatus(op, ol::Ok);
                MLOGW("update", "the S3 gives up the new app %s: back to the previous one", MANTIS_VERSION_FULL);
                g_revert = true;
                g_restartAt = millis() + 600;
                if (g_restartAt == 0) g_restartAt = 1;
            }
            break;
        case ol::Speed: {
            const uint32_t baud = len >= 5 ? ol::get32(p + 1) : 0;
            if (baud < ol::kMinBaud || baud > ol::kMaxBaud) {
                sendStatus(op, ol::BadArgs, baud, "unsupported speed");
                break;
            }
            sendStatus(op, ol::Ok, baud);  // at the present speed: setBaud sends it out before it changes
            linkota::setBaud(baud);
            break;
        }
        case ol::Again: {
            const uint8_t forOp = len >= 2 ? p[1] : 0;
            const int k = keptIndex(forOp);
            if (k < 0) {
                sendStatus(op, ol::BadArgs, 0, "no such job");
            } else if (g_job && g_jobOp == forOp) {
                sendStatus(forOp, ol::Busy, 0, "running");
            } else if (g_kept[k].valid) {
                sendStatus(forOp, g_kept[k].o.code, g_kept[k].o.value, g_kept[k].o.msg);
            } else {
                sendStatus(forOp, ol::NotStarted, 0, "none");
            }
            break;
        }
        case ol::Pattern: {
            const uint32_t size = len >= 5 ? ol::get32(p + 1) : 0;
            if (g_job) {
                sendStatus(op, ol::Busy, 0, "busy");
                break;
            }
            if (size == 0 || size > kMaxPattern) {
                sendStatus(op, ol::BadArgs, 0, "bad size");
                break;
            }
            dropHold();
            g_hold = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (g_hold == nullptr) {
                sendStatus(op, ol::DownloadFailed, 0, "no memory");
                break;
            }
            ol::testPattern(g_hold, size);
            g_holdLen = size;
            sendStatus(op, ol::Ok, size);
            break;
        }
        case ol::TcpSend: {
            if (len < 6) break;
            const uint32_t off = ol::get32(p + 1);
            if (!g_tcpOpen) {
                sendAck(ol::NotStarted, 0);
            } else if (off < g_txNext) {
                sendAck(ol::Ok, g_txNext);  // written already (our Ack was lost)
            } else if (off == g_txNext && !g_txReady) {
                g_txLen = len - 5;
                memcpy(g_txBuf, p + 5, g_txLen);
                g_txReady = true;  // the task writes it and acknowledges
            }  // else: the same piece again while it is being written - the Ack follows
            break;
        }
        case ol::TcpAck:
            if (len >= 5) g_tcpAckNext = ol::get32(p + 1);
            break;
        case ol::TcpClose:
            if (g_tcpOpen) g_closeAsked = true;  // the task closes it and answers
            else sendStatus(op, ol::Ok);
            break;
        default:
            break;
    }
}

}  // namespace

// True also while a Revert waits for its restart: the app must not be kept on the way out.
bool radioAwaitsKeep() { return g_awaitKeep || g_revert; }

#if defined(MANTIS_OTA_TEST)
void radioTestAwaitKeep() { setAwaitKeep(true); }
#endif

void radioBegin() {
    linkota::setHandler(onFrame);
    WiFi.onEvent(onStaDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    Preferences p;
    bool await = false;
    if (p.begin(kPrefs, true)) {
        await = p.getBool("awaitkeep", false);
        p.end();
    }
    // Only a new app on trial waits: the mark of one that went back (the bootloader's rollback) is stale.
    if (await && !runningPending()) setAwaitKeep(false);
    else g_awaitKeep = await;
    if (g_awaitKeep) MLOGI("update", "new app %s on trial: kept when the S3 says so", MANTIS_VERSION_FULL);
}

void radioLoop() {
    const uint32_t now = millis();
    if (g_restartAt != 0 && static_cast<int32_t>(now - g_restartAt) >= 0) {
        if (g_revert) {
            // A restart with the new app still on trial: the bootloader gives it up and starts the previous
            // one. (esp_ota_mark_app_invalid_rollback_and_reboot would refuse after the first update that
            // followed a flash from the PC: the OTA table holds no entry for the previous app then, while
            // the bootloader falls back to the first slot, where the PC wrote it.)
            MLOGW("update", "restarting: the bootloader goes back to the previous app");
            delay(50);
            ESP.restart();
        }
        MLOGI("update", "restarting into the new app");
        delay(50);
        ESP.restart();
    }
    // The fast speed lasts while the S3 talks at it: 3 s with no frame (it went back on its own, or it
    // restarted at the board's speed) and the C5 goes back too.
    if (linkota::baud() != linkota::ownBaud() && !c5::linkUp()) {
        MLOGW("update", "no frame at %lu baud: back to %lu", static_cast<unsigned long>(linkota::baud()),
              static_cast<unsigned long>(linkota::ownBaud()));
        linkota::setBaud(linkota::ownBaud());
    }
    // An S3 that fell silent in the middle of its requests: what they took is let go.
    if (!g_job && (g_hold != nullptr || g_joinedSsid[0] != '\0' || g_ethByUs) && now - g_lastOta > kIdleLeaveMs) {
        MLOGI("update", "no word from the S3: letting go of the update's network and memory");
        doLeave();
    }
}

}  // namespace mantis::fwupdate::detail

#endif  // !MANTIS_HAS_DISPLAY
