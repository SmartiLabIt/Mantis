// Mantis - tool "update": the S3's side - the checks, the installs, the settings. See fwupdate.h.
//
// A job (a check or an install) runs on a task of its own; the screen and the console read a copy of the
// status. The C5 is reached with the frames of mantis_otalink.h: its answers arrive on the main loop
// (the link's handler) and are left in a mailbox the job waits on.
//
// The ticket of each board is checked before anything is written: the signature (Ed25519, the console's
// public key below), the product, the board, the chip, a newer version, the same partition table and a
// size that fits the free slot. Only the app is written, into the free slot; the bootloader, the table
// and the settings are never touched over the air. The C5 goes first: the S3 that drives it is the one
// that works now. Then the S3 itself, which restarts last. Both or none: a device still being wired, with
// no C5 on the link, would otherwise update its S3 alone and end up with two versions.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>
#include <Ed25519.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mbedtls/sha256.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/keepawake.h"
#include "core/wifi_radio.h"
#include "core/log.h"
#include "mantis_fwticket.h"
#include "mantis_otalink.h"
#include "mantis_version.h"
#include "net/https.h"
#include "tools/fwupdate/fwupdate.h"
#include "tools/fwupdate/fwupdate_internal.h"
#include "tools/link/link.h"
#include "tools/netscan/netscan.h"
#include "ui/ui.h"

namespace mantis::fwupdate {

namespace ol = mantis::otalink;
namespace ft = mantis::fwticket;
using namespace detail;

namespace {

// The SmartiLab console's public key for firmware tickets (GET /sc/api/firmware/update-key; not a secret).
constexpr uint8_t kPublicKey[32] = {0x33, 0x7d, 0x4c, 0x60, 0x63, 0x76, 0x94, 0xef, 0x28, 0x0a, 0xfc,
                                    0x73, 0x34, 0xfc, 0xac, 0x6a, 0xc0, 0x4a, 0x15, 0xc9, 0xb8, 0xbf,
                                    0xdf, 0x19, 0x59, 0xe6, 0x07, 0x13, 0x68, 0xb7, 0xfe, 0x5d};

constexpr const char* kPcUrl = "https://smartilab.it/firmware/#/mantis";
constexpr const char* kPrefs = "update";
constexpr uint32_t kCheckAtStartMs = 3000;  // the check at start: as the menu comes up after the splash
constexpr uint32_t kAckWaitMs = 1500;
constexpr int kTries = 10;

// ---- the status, shared with the screen and the console ----

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
volatile bool g_busy = false;

// What the C5 answered (written by the link's handler on the main loop).
struct Mail {
    uint32_t infoSeq;
    uint8_t info[160];
    uint8_t infoLen;
    uint32_t statusSeq;
    uint8_t stFor, stCode;
    uint32_t stValue;
    char stMsg[56];
    uint32_t ackSeq;
    uint8_t ackCode;
    uint32_t ackNext;
    uint32_t dataSeq;
    uint32_t dataOff;
    uint8_t dataLen;
    uint8_t data[ol::kMaxChunk];
    uint32_t endSeq;
    uint8_t endCode;
    uint32_t endTotal;
    uint32_t netSeq;
    uint8_t netLink, netIp;
};

struct AppPlan {
    bool go;
    uint32_t size;
    uint8_t sha[32];
    char url[200];
    char version[24];
};
// Everything the job, the link's handler and the screen share, in PSRAM: the S3's internal RAM is full.
struct State {
    Status st;
    Mail mail;
    AppPlan planS3;
    AppPlan planC5;
    WifiNet nets[24];  // the last scan, strongest first
    uint8_t netCount;
    char joinSsid[33];  // the network to try (startJoin)
    char joinPass[65];
};
State* S = nullptr;

void setPhase(Phase p) {
    portENTER_CRITICAL(&g_mux);
    S->st.phase = p;
    portEXIT_CRITICAL(&g_mux);
}

void setStep(const char* step, uint32_t done = 0, uint32_t total = 0) {
    portENTER_CRITICAL(&g_mux);
    strncpy(S->st.step, step, sizeof(S->st.step) - 1);
    S->st.step[sizeof(S->st.step) - 1] = '\0';
    S->st.done = done;
    S->st.total = total;
    portEXIT_CRITICAL(&g_mux);
}

void setProgress(uint32_t done, uint32_t total) {
    portENTER_CRITICAL(&g_mux);
    S->st.done = done;
    S->st.total = total;
    portEXIT_CRITICAL(&g_mux);
}

void setMessage(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void setMessage(const char* fmt, ...) {
    char m[sizeof(S->st.message)];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof(m), fmt, ap);
    va_end(ap);
    portENTER_CRITICAL(&g_mux);
    memcpy(S->st.message, m, sizeof(m));
    portEXIT_CRITICAL(&g_mux);
}

void setWifi(WifiState w, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void setWifi(WifiState w, const char* fmt, ...) {
    char m[sizeof(S->st.wifiMsg)];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof(m), fmt, ap);
    va_end(ap);
    portENTER_CRITICAL(&g_mux);
    S->st.wifi = w;
    memcpy(S->st.wifiMsg, m, sizeof(m));
    portEXIT_CRITICAL(&g_mux);
}

void setCable(Cable c) {
    portENTER_CRITICAL(&g_mux);
    S->st.cable = c;
    portEXIT_CRITICAL(&g_mux);
}

void setBoard(bool c5, const BoardStatus& b) {
    portENTER_CRITICAL(&g_mux);
    (c5 ? S->st.c5 : S->st.s3) = b;
    portEXIT_CRITICAL(&g_mux);
}

void fail(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void fail(const char* fmt, ...) {
    char m[sizeof(S->st.message)];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof(m), fmt, ap);
    va_end(ap);
    portENTER_CRITICAL(&g_mux);
    memcpy(S->st.message, m, sizeof(m));
    S->st.phase = Phase::Failed;
    portEXIT_CRITICAL(&g_mux);
    MLOGW("update", "%s", m);
}

// ---- the mailbox ----


void copyMsg(char* out, size_t cap, const uint8_t* p, size_t len) {
    const size_t n = len < cap - 1 ? len : cap - 1;
    memcpy(out, p, n);
    out[n] = '\0';  // the C5 ends it with a NUL; a frame cut short still makes a string
}

void onFrame(const uint8_t* p, uint8_t len) {
    portENTER_CRITICAL(&g_mux);
    switch (p[0]) {
        case ol::Info:
            S->mail.infoLen = len < sizeof(S->mail.info) ? len : sizeof(S->mail.info);
            memcpy(S->mail.info, p, S->mail.infoLen);
            ++S->mail.infoSeq;
            break;
        case ol::Status:
            if (len >= 7) {
                S->mail.stFor = p[1];
                S->mail.stCode = p[2];
                S->mail.stValue = ol::get32(p + 3);
                copyMsg(S->mail.stMsg, sizeof(S->mail.stMsg), p + 7, len - 7);
                ++S->mail.statusSeq;
            }
            break;
        case ol::Ack:
            if (len >= 6) {
                S->mail.ackCode = p[1];
                S->mail.ackNext = ol::get32(p + 2);
                ++S->mail.ackSeq;
            }
            break;
        case ol::TcpData:
            if (len >= 5 && len - 5 <= ol::kMaxChunk) {
                S->mail.dataOff = ol::get32(p + 1);
                S->mail.dataLen = static_cast<uint8_t>(len - 5);
                memcpy(S->mail.data, p + 5, S->mail.dataLen);
                ++S->mail.dataSeq;
            }
            break;
        case ol::TcpEnd:
            if (len >= 6) {
                S->mail.endCode = p[1];
                S->mail.endTotal = ol::get32(p + 2);
                ++S->mail.endSeq;
            }
            break;
        case ol::Net:
            if (len >= 3) {
                S->mail.netLink = p[1];
                S->mail.netIp = p[2];
                ++S->mail.netSeq;
            }
            break;
        default:
            break;
    }
    portEXIT_CRITICAL(&g_mux);
}

uint32_t seqOf(const uint32_t& s) {
    portENTER_CRITICAL(&g_mux);
    const uint32_t v = s;
    portEXIT_CRITICAL(&g_mux);
    return v;
}

// Waits until `seq` moves past `since`; false on timeout.
bool waitSeq(const uint32_t& seq, uint32_t since, uint32_t timeoutMs) {
    const uint32_t t0 = millis();
    while (millis() - t0 < timeoutMs) {
        if (seqOf(seq) != since) return true;
        vTaskDelay(1);
    }
    return false;
}

void sendOp(const uint8_t* p, size_t n) { linkota::send(p, static_cast<uint8_t>(n)); }

// Waits for the Status of `op` (others are skipped). False on timeout.
bool waitStatus(uint8_t op, uint32_t since, uint32_t timeoutMs, uint8_t* code, uint32_t* value, char* msg,
                size_t msgCap) {
    const uint32_t t0 = millis();
    uint32_t seen = since;
    while (millis() - t0 < timeoutMs) {
        if (seqOf(S->mail.statusSeq) != seen) {
            portENTER_CRITICAL(&g_mux);
            seen = S->mail.statusSeq;
            const bool mine = S->mail.stFor == op;
            if (mine) {
                *code = S->mail.stCode;
                if (value) *value = S->mail.stValue;
                if (msg) {
                    strncpy(msg, S->mail.stMsg, msgCap - 1);
                    msg[msgCap - 1] = '\0';
                }
            }
            portEXIT_CRITICAL(&g_mux);
            if (mine) return true;
        }
        vTaskDelay(1);
    }
    return false;
}

// ---- the C5's state ----

struct PeerOta {
    bool capable;
    bool pending;
    uint32_t slotSize;
    uint8_t table[32];
    char version[28];
    char board[16];
    char chip[12];
};

bool askInfo(PeerOta& out, uint32_t timeoutMs) {
    const uint32_t since = seqOf(S->mail.infoSeq);
    const uint8_t hello = ol::Hello;
    sendOp(&hello, 1);
    if (!waitSeq(S->mail.infoSeq, since, timeoutMs)) return false;
    uint8_t p[160];
    uint8_t n;
    portENTER_CRITICAL(&g_mux);
    n = S->mail.infoLen;
    memcpy(p, S->mail.info, n);
    portEXIT_CRITICAL(&g_mux);
    if (n < 41 || p[1] != ol::kProto) return false;
    memset(&out, 0, sizeof(out));
    out.capable = p[2] != 0;
    out.pending = p[3] != 0;
    out.slotSize = ol::get32(p + 5);
    memcpy(out.table, p + 9, 32);
    size_t i = 41;
    char* fields[3] = {out.version, out.board, out.chip};
    const size_t caps[3] = {sizeof(out.version), sizeof(out.board), sizeof(out.chip)};
    for (int f = 0; f < 3 && i < n; ++f) {
        size_t k = 0;
        while (i < n && p[i] != '\0') {
            if (k + 1 < caps[f]) fields[f][k++] = static_cast<char>(p[i]);
            ++i;
        }
        fields[f][k] = '\0';
        ++i;
    }
    return true;
}

bool askInfoTries(PeerOta& out) {
    for (int t = 0; t < 3; ++t)
        if (askInfo(out, 3000)) return true;
    return false;
}

// Before any network: the C5 must answer, as the two boards update together. Not the link alone but the
// update's own Hello, which also tells a C5 too old to be updated over the link. True on a board profile
// without a link: there is no second board.
bool peerReady(Net net, PeerOta& out) {
    if (!c5::available()) return true;
    setStep("C5: asking its version");
    if (askInfoTries(out)) return true;
    if (net == Net::Lan) setCable(Cable::NoC5);
    fail("The C5 does not answer: the two boards update together.");
    return false;
}

// ---- the network ----

bool g_joinedByUs = false;  // we joined the Wi-Fi network for the job (leave it after)
volatile uint8_t g_dropReason = 0;  // why the last Wi-Fi connection failed (wifi_err_reason_t)

void onStaDisconnected(arduino_event_id_t, arduino_event_info_t info) {
    g_dropReason = info.wifi_sta_disconnected.reason;
}

// Why a Wi-Fi connection failed, in words the user can act on.
const char* dropText(uint8_t reason) {
    switch (reason) {
        case WIFI_REASON_NO_AP_FOUND:
        case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
            return "Network not found (out of range, or not 2.4 GHz)";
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

// Joins `ssid`; sets the Wi-Fi state either way. True if it connected.
bool joinWifi(const char* ssid, const char* pass) {
    setWifi(WifiState::Joining, "Connecting to %s...", ssid);
    g_dropReason = 0;
    char st[48];
    const bool ok = pass ? netscan::join(ssid, pass, st, sizeof(st)) : netscan::joinSaved(st, sizeof(st));
    if (ok) {
        setWifi(WifiState::Joined, "Connected to %s", ssid);
        return true;
    }
    setWifi(WifiState::Failed, "%s", dropText(g_dropReason));
    return false;
}

bool connect(Net net) {
    if (net == Net::Wifi) {
        if (!netscan::hasCreds()) {
            setWifi(WifiState::Failed, "No Wi-Fi network chosen");
            fail("Choose a Wi-Fi network first.");
            return false;
        }
        if (netscan::joined()) return true;
        setStep("Connecting to the Wi-Fi network");
        if (!joinWifi(netscan::savedSsid(), nullptr)) {
            fail("Wi-Fi %s.", S->st.wifiMsg);
            return false;
        }
        g_joinedByUs = true;
        return true;
    }
    if (!c5::available() || !c5::linkUp()) {
        setCable(Cable::NoC5);
        fail("The C5 does not answer: the cable goes on its Ethernet.");
        return false;
    }
    setStep("Bringing up the cable");
    const uint32_t since = seqOf(S->mail.netSeq);
    const uint8_t op = ol::NetUp;
    sendOp(&op, 1);
    if (!waitSeq(S->mail.netSeq, since, 25000)) {
        setCable(Cable::NoC5);
        fail("The C5 did not report its Ethernet.");
        return false;
    }
    portENTER_CRITICAL(&g_mux);
    const bool link = S->mail.netLink != 0;
    const bool ip = S->mail.netIp != 0;
    portEXIT_CRITICAL(&g_mux);
    if (!link) {
        setCable(Cable::NoCable);
        fail("No cable on the C5's Ethernet.");
        return false;
    }
    if (!ip) {
        setCable(Cable::NoAddress);
        fail("The wired network gave no address.");
        return false;
    }
    setCable(Cable::Up);
    return true;
}

void disconnect(Net net) {
    if (net == Net::Wifi && g_joinedByUs) {
        netscan::leave();
        g_joinedByUs = false;
    }
}

// ---- downloads, over Wi-Fi here or over the cable through the C5 ----

// The cable: a TCP connection the C5 opens on its Ethernet and carries over the link. TLS runs here.
class Tunnel : public https::Transport {
public:
    bool connect(const char* host, uint16_t port) override {
        uint8_t p[4 + 64];
        p[0] = ol::TcpOpen;
        p[1] = static_cast<uint8_t>(port);
        p[2] = static_cast<uint8_t>(port >> 8);
        const size_t hl = strnlen(host, 62);
        memcpy(p + 3, host, hl);
        p[3 + hl] = '\0';
        for (int t = 0; t < 25; ++t) {  // Busy while the C5's previous job winds down
            const uint32_t since = seqOf(S->mail.statusSeq);
            sendOp(p, 4 + hl);
            uint8_t code = 0xFF;
            if (!waitStatus(ol::TcpOpen, since, 30000, &code, nullptr, nullptr, 0)) return false;
            if (code == ol::Ok) {
                open_ = true;
                ended_ = false;
                txOff_ = rxNext_ = 0;
                have_ = pos_ = 0;
                seenData_ = seqOf(S->mail.dataSeq);
                seenEnd_ = seqOf(S->mail.endSeq);
                return true;
            }
            if (code != ol::Busy) return false;
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        return false;
    }

    bool write(const uint8_t* data, size_t len) override {
        size_t i = 0;
        uint8_t p[5 + ol::kMaxChunk];
        while (i < len) {
            const size_t k = ol::fitStuffed(data + i, len - i, ol::kMaxChunk);
            p[0] = ol::TcpSend;
            ol::put32(p + 1, txOff_);
            memcpy(p + 5, data + i, k);
            bool moved = false;
            for (int t = 0; t < kTries && !moved; ++t) {
                const uint32_t since = seqOf(S->mail.ackSeq);
                sendOp(p, 5 + k);
                if (!waitSeq(S->mail.ackSeq, since, 3000)) continue;
                portENTER_CRITICAL(&g_mux);
                const uint8_t c = S->mail.ackCode;
                const uint32_t next = S->mail.ackNext;
                portEXIT_CRITICAL(&g_mux);
                if (c != ol::Ok) return false;
                if (next == txOff_ + k) moved = true;  // else an old Ack: send the piece again
            }
            if (!moved) return false;
            txOff_ += static_cast<uint32_t>(k);
            i += k;
        }
        return true;
    }

    int read(uint8_t* buf, size_t len, uint32_t timeoutMs) override {
        if (pos_ < have_) return take(buf, len);
        if (ended_) return endOk_ ? 0 : -1;
        const uint32_t t0 = millis();
        while (millis() - t0 < timeoutMs) {
            bool data = false, end = false;
            uint32_t off = 0;
            portENTER_CRITICAL(&g_mux);
            if (S->mail.dataSeq != seenData_) {
                seenData_ = S->mail.dataSeq;
                off = S->mail.dataOff;
                have_ = S->mail.dataLen;
                memcpy(piece_, S->mail.data, have_);
                data = true;
            } else if (S->mail.endSeq != seenEnd_) {
                seenEnd_ = S->mail.endSeq;
                endOk_ = S->mail.endCode == ol::Ok;
                end = true;
            }
            portEXIT_CRITICAL(&g_mux);
            if (data) {
                const bool fresh = off == rxNext_;
                if (fresh) rxNext_ += static_cast<uint32_t>(have_);
                uint8_t ack[5] = {ol::TcpAck};
                ol::put32(ack + 1, rxNext_);
                sendOp(ack, sizeof(ack));  // a piece sent twice is acknowledged again
                if (fresh) {
                    pos_ = 0;
                    return take(buf, len);
                }
                have_ = pos_ = 0;
                continue;
            }
            if (end) {
                ended_ = true;
                open_ = false;
                return endOk_ ? 0 : -1;
            }
            vTaskDelay(1);
        }
        return -2;
    }

    void close() override {
        if (!open_) return;
        open_ = false;
        const uint32_t since = seqOf(S->mail.statusSeq);
        const uint8_t op = ol::TcpClose;
        sendOp(&op, 1);
        uint8_t code;
        waitStatus(ol::TcpClose, since, 5000, &code, nullptr, nullptr, 0);
    }

private:
    int take(uint8_t* buf, size_t len) {
        const size_t k = len < have_ - pos_ ? len : have_ - pos_;
        memcpy(buf, piece_ + pos_, k);
        pos_ += k;
        return static_cast<int>(k);
    }

    uint8_t piece_[ol::kMaxChunk];
    size_t have_ = 0, pos_ = 0;
    uint32_t txOff_ = 0, rxNext_ = 0;
    uint32_t seenData_ = 0, seenEnd_ = 0;
    bool open_ = false, ended_ = false, endOk_ = true;
};

Tunnel g_tunnel;

https::Transport& transportFor(Net net) {
    return net == Net::Lan ? static_cast<https::Transport&>(g_tunnel) : https::socketTransport();
}

void postInstalled(Net net, const char* board) {
    char url[96];
    char body[96];
    snprintf(url, sizeof(url), "%s/installed", kApiBase);
    snprintf(body, sizeof(body), "{\"offer\":\"%s\",\"board\":\"%s\",\"kind\":\"update\"}", kProduct, board);
    https::postJson(transportFor(net), url, body);  // statistics only: a failure changes nothing
}

// ---- the tickets ----

struct Buf {
    char* data;
    size_t cap;
    size_t len;
};

bool sinkBuf(const uint8_t* d, size_t n, void* ctx) {
    Buf& b = *static_cast<Buf*>(ctx);
    if (b.len + n + 1 > b.cap) return false;
    memcpy(b.data + b.len, d, n);
    b.len += n;
    b.data[b.len] = '\0';
    return true;
}


void setReason(BoardStatus& b, Board state, const char* reason) {
    b.state = state;
    strncpy(b.reason, reason, sizeof(b.reason) - 1);
    b.reason[sizeof(b.reason) - 1] = '\0';
}

// Asks for the ticket of `board`, checks it, and says what it means for a board that runs `current`.
void checkBoard(Net net, const char* board, const char* chip, const char* current, bool capable, uint32_t slotSize,
                const uint8_t table[32], BoardStatus& bs, AppPlan& plan) {
    plan = AppPlan{};
    char* body = static_cast<char*>(heap_caps_malloc(8192, MALLOC_CAP_SPIRAM));
    uint8_t* data = static_cast<uint8_t*>(heap_caps_malloc(6144, MALLOC_CAP_SPIRAM));
    ft::Ticket* t = static_cast<ft::Ticket*>(heap_caps_malloc(sizeof(ft::Ticket), MALLOC_CAP_SPIRAM));
    if (!body || !data || !t) {
        setReason(bs, Board::Error, "no memory");
        free(body);
        free(data);
        free(t);
        return;
    }
    char url[160];
    snprintf(url, sizeof(url), "%s/update/%s/%s", kApiBase, kProduct, board);
    Buf b{body, 8192, 0};
    body[0] = '\0';
    const https::Result f = https::get(transportFor(net), url, sinkBuf, &b, 8191);
    do {
        if (!f.ok) {
            if (f.status == 404) {
                setReason(bs, Board::NotReleased, "");
            } else {
                setReason(bs, Board::Error, f.error[0] ? f.error : "no answer");
            }
            break;
        }
        // {"ok":true,"ticket":"SLFW1.<data>.<signature>",...}: the ticket is base64url and dots only.
        const char* k = strstr(body, "\"ticket\"");
        const char* start = k ? strchr(k + 8, '"') : nullptr;
        const char* end = start ? strchr(start + 1, '"') : nullptr;
        if (!start || !end) {
            setReason(bs, Board::Error, "no ticket in the answer");
            break;
        }
        *const_cast<char*>(end) = '\0';
        size_t dlen = 0;
        uint8_t sig[64];
        if (!ft::split(start + 1, data, 6143, &dlen, sig)) {
            setReason(bs, Board::Error, "the ticket is not readable");
            break;
        }
        if (!Ed25519::verify(sig, kPublicKey, data, dlen)) {
            setReason(bs, Board::Error, "the ticket's signature does not check out");
            break;
        }
        if (!ft::parse(reinterpret_cast<const char*>(data), dlen, *t)) {
            setReason(bs, Board::Error, "the ticket is not readable");
            break;
        }
        if (t->v != 1 || strcmp(t->type, "fw-update") != 0 || strcmp(t->product, kProduct) != 0 ||
            strcmp(t->board, board) != 0 || strcmp(t->chip, chip) != 0) {
            setReason(bs, Board::Error, "the ticket is for another board");
            break;
        }
        strncpy(bs.latest, t->version, sizeof(bs.latest) - 1);
        strncpy(bs.notes, t->notes, sizeof(bs.notes) - 1);
        if (ft::compareVersions(t->version, current) <= 0) {
            setReason(bs, Board::UpToDate, "");
            break;
        }
        const ft::Part* app = ft::findPart(*t, "app");
        if (!capable) {
            setReason(bs, Board::NeedsPc, "its partition table has one app slot");
        } else if (!t->hasPartitions || app == nullptr) {
            setReason(bs, Board::NeedsPc, "the version is one whole image");
        } else if (memcmp(t->partitions, table, 32) != 0) {
            setReason(bs, Board::NeedsPc, "the version changes the partition table");
        } else if (app->size > slotSize) {
            setReason(bs, Board::NeedsPc, "the app is larger than the free slot");
        } else {
            setReason(bs, Board::Available, "");
            bs.size = app->size;
            plan.go = true;
            plan.size = app->size;
            memcpy(plan.sha, app->sha256, 32);
            strncpy(plan.url, app->url, sizeof(plan.url) - 1);
            strncpy(plan.version, t->version, sizeof(plan.version) - 1);
        }
    } while (false);
    MLOGI("update", "%s: runs %s, released %s -> %d %s", board, current, bs.latest[0] ? bs.latest : "-",
          static_cast<int>(bs.state), bs.reason);
    free(body);
    free(data);
    free(t);
}

// ---- the jobs ----

enum class Kind : uint8_t { Check, CheckAtStart, Install, LinkTest, Scan, Join };

// The networks the S3 can join (its radio is 2.4 GHz only): one row per name, the strongest first.
void scanStop() {}
void runScan() {
    setWifi(WifiState::Scanning, "Looking for networks...");
    if (netscan::joined()) netscan::leave();
    wifiradio::claim(&scanStop);
    const int16_t n = WiFi.scanNetworks(false, false, false, 300);
    uint8_t count = 0;
    WifiNet nets[24];
    for (int16_t i = 0; i < n; ++i) {
        const String name = WiFi.SSID(i);
        if (name.length() == 0 || name.length() > 32) continue;  // hidden networks: no name to show
        const int8_t rssi = static_cast<int8_t>(WiFi.RSSI(i));
        int k = 0;
        while (k < count && strcmp(nets[k].ssid, name.c_str()) != 0) ++k;
        if (k < count) {  // the same name again (another access point): keep the stronger
            if (rssi > nets[k].rssi) nets[k].rssi = rssi;
            continue;
        }
        if (count >= 24) continue;
        snprintf(nets[count].ssid, sizeof(nets[count].ssid), "%s", name.c_str());
        nets[count].rssi = rssi;
        nets[count].open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
        ++count;
    }
    WiFi.scanDelete();
    wifiradio::release(&scanStop);
    for (int i = 1; i < count; ++i)  // strongest first
        for (int j = i; j > 0 && nets[j].rssi > nets[j - 1].rssi; --j) {
            const WifiNet t = nets[j];
            nets[j] = nets[j - 1];
            nets[j - 1] = t;
        }
    portENTER_CRITICAL(&g_mux);
    memcpy(S->nets, nets, sizeof(nets));
    S->netCount = count;
    portEXIT_CRITICAL(&g_mux);
    if (n < 0) setWifi(WifiState::Failed, "The scan did not work");
    else setWifi(WifiState::Scanned, "%u network%s found", count, count == 1 ? "" : "s");
}

// Whether smartilab.it answers over the Wi-Fi now joined: the internet, end to end (DNS, TLS included).
void probeInternet() {
    setWifi(WifiState::Joining, "Checking the internet...");
    char buf[256];
    Buf b{buf, sizeof(buf), 0};
    char url[96];
    snprintf(url, sizeof(url), "%s/update-key", kApiBase);
    const https::Result r = https::get(https::socketTransport(), url, sinkBuf, &b, sizeof(buf) - 1);
    if (r.ok) setWifi(WifiState::Online, "%s", netscan::savedSsid());
    else setWifi(WifiState::NoInternet, "No internet: %s", r.error);
}

// Tries the network; saves it (the device's Wi-Fi network) only if the password is accepted, checks the
// internet through it, then leaves it.
void runJoin() {
    char ssid[33], pass[65];
    portENTER_CRITICAL(&g_mux);
    memcpy(ssid, S->joinSsid, sizeof(ssid));
    memcpy(pass, S->joinPass, sizeof(pass));
    memset(S->joinPass, 0, sizeof(S->joinPass));
    portEXIT_CRITICAL(&g_mux);
    if (netscan::joined()) netscan::leave();
    if (joinWifi(ssid, pass)) {
        netscan::saveCreds(ssid, pass);
        probeInternet();
        netscan::leave();
    }
    memset(pass, 0, sizeof(pass));
}

void runCheck(Net net, bool atStart) {
    BoardStatus s3{}, c5{};
    strncpy(s3.current, MANTIS_VERSION_FULL, sizeof(s3.current) - 1);
    setBoard(false, s3);
    setBoard(true, c5);
    S->planS3 = AppPlan{};
    S->planC5 = AppPlan{};
    portENTER_CRITICAL(&g_mux);
    S->st.installable = false;
    portEXIT_CRITICAL(&g_mux);
    setPhase(Phase::Connecting);
    setMessage("%s", "");
    PeerOta peer{};
    if (!peerReady(net, peer)) {
        setReason(c5, Board::Missing, "the C5 does not answer");
        setBoard(true, c5);
        return;
    }
    if (!connect(net)) return;
    setPhase(Phase::Checking);

    setStep("S3: asking smartilab.it");
    uint8_t table[32] = {};
    const esp_partition_t* slot = freeSlot();
    ownTableSha(table);
    checkBoard(net, kBoardS3, kChipS3, MANTIS_VERSION_FULL, slot != nullptr, slot ? slot->size : 0, table, s3,
               S->planS3);
    setBoard(false, s3);

    // smartilab.it answered (whatever it said): the internet works.
    if (net == Net::Wifi && s3.state != Board::Error) setWifi(WifiState::Online, "%s", netscan::savedSsid());
    else if (net == Net::Wifi) setWifi(WifiState::NoInternet, "No internet: %s", s3.reason);

    if (!c5::available()) {
        setReason(c5, Board::Missing, "no second board");
    } else {
        setStep("C5: asking smartilab.it");
        strncpy(c5.current, peer.version, sizeof(c5.current) - 1);
        checkBoard(net, kBoardC5, kChipC5, peer.version, peer.capable, peer.slotSize, peer.table, c5, S->planC5);
    }
    setBoard(true, c5);
    disconnect(net);

    // Both or none: a board whose check did not go through holds the other one back too.
    auto checked = [](const BoardStatus& b) { return b.state == Board::UpToDate || b.state == Board::Available; };
    if (!checked(s3) || (c5::available() && !checked(c5))) S->planS3.go = S->planC5.go = false;
    const bool any = S->planS3.go || S->planC5.go;
    const bool pc = s3.state == Board::NeedsPc || c5.state == Board::NeedsPc;
    if (pc) {
        setMessage("Install this version from the PC: %s", kPcUrl);
    } else if (any) {
        setMessage("A newer version is ready to install.");
    } else if (s3.state == Board::Error || c5.state == Board::Error) {
        setMessage("The check did not complete.");
    } else if (s3.state == Board::NotReleased || c5.state == Board::NotReleased) {
        setMessage("smartilab.it has no released version yet.");
    } else {
        setMessage("Up to date.");
    }
    portENTER_CRITICAL(&g_mux);
    S->st.phase = Phase::Checked;
    S->st.installable = any;
    if (atStart && any) S->st.availableAtStart = true;
    portEXIT_CRITICAL(&g_mux);
}

// Sends an image to the C5's free slot piece by piece, each acknowledged, then asks it to check and keep it.
// `finishCode` gets the C5's answer to Finish. `what` names it in the steps ("app").
bool sendImageToC5(const uint8_t* img, uint32_t size, const uint8_t sha[32], const char* what,
                   uint8_t* finishCode = nullptr) {
    char step[48];
    setStep("C5: opening its free slot");
    uint8_t b[37] = {ol::Begin};
    ol::put32(b + 1, size);
    memcpy(b + 5, sha, 32);
    uint32_t since = seqOf(S->mail.statusSeq);
    sendOp(b, sizeof(b));
    uint8_t code = 0xFF;
    if (!waitStatus(ol::Begin, since, 10000, &code, nullptr, nullptr, 0) || code != ol::Ok) {
        fail("C5: it cannot open its free slot (%u).", code);
        return false;
    }

    snprintf(step, sizeof(step), "C5: sending the %s", what);
    setStep(step, 0, size);
    uint32_t off = 0;
    uint8_t p[5 + ol::kMaxChunk];
    while (off < size) {
        const size_t n = ol::fitStuffed(img + off, size - off, ol::kMaxChunk);
        p[0] = ol::Data;
        ol::put32(p + 1, off);
        memcpy(p + 5, img + off, n);
        bool moved = false;
        for (int t = 0; t < kTries && !moved; ++t) {
            const uint32_t ackSince = seqOf(S->mail.ackSeq);
            sendOp(p, 5 + n);
            if (!waitSeq(S->mail.ackSeq, ackSince, kAckWaitMs)) continue;
            portENTER_CRITICAL(&g_mux);
            const uint8_t c = S->mail.ackCode;
            const uint32_t next = S->mail.ackNext;
            portEXIT_CRITICAL(&g_mux);
            if ((c == ol::Ok || c == ol::BadOffset) && next <= size) {
                // Normally next = off + n. An old ack (next = off) means: send this piece again; the C5 being
                // elsewhere (it never should) means: go on from where it is.
                if (next != off) {
                    off = next;
                    moved = true;
                }
            } else {
                fail("C5: writing failed (%u).", c);
                return false;
            }
        }
        if (!moved) {
            fail("C5: it stopped taking the %s.", what);
            return false;
        }
        setProgress(off, size);
    }

    snprintf(step, sizeof(step), "C5: checking the %s", what);
    setStep(step);
    since = seqOf(S->mail.statusSeq);
    const uint8_t fin = ol::Finish;
    sendOp(&fin, 1);
    const bool answered = waitStatus(ol::Finish, since, 30000, &code, nullptr, nullptr, 0);
    if (finishCode) {  // the caller judges the answer (the link test expects a refusal)
        *finishCode = answered ? code : 0xFF;
        return answered && code == ol::Ok;
    }
    if (!answered || code != ol::Ok) {
        fail("C5: the %s does not check out (%u).", what, answered ? code : 0xFF);
        return false;
    }
    return true;
}

// The C5's new app: downloaded whole into PSRAM (over the Wi-Fi, or through the C5 itself over the cable),
// checked against the ticket, then sent to the C5 piece by piece.
bool sendC5OverLink(Net net) {
    const AppPlan& pl = S->planC5;
    uint8_t* img = static_cast<uint8_t*>(heap_caps_malloc(pl.size, MALLOC_CAP_SPIRAM));
    if (!img) {
        fail("No memory for the C5's app.");
        return false;
    }
    setStep(net == Net::Lan ? "C5: downloading over the cable" : "C5: downloading", 0, pl.size);
    struct Ctx {
        uint8_t* img;
        uint32_t len, size;
    } ctx{img, 0, pl.size};
    const https::Result f = https::get(
        transportFor(net), pl.url,
        [](const uint8_t* d, size_t n, void* c) {
            Ctx& x = *static_cast<Ctx*>(c);
            if (x.len + n > x.size) return false;
            memcpy(x.img + x.len, d, n);
            x.len += n;
            setProgress(x.len, x.size);
            return true;
        },
        &ctx, pl.size);
    uint8_t sha[32];
    mbedtls_sha256(img, ctx.len, sha, 0);
    if (!f.ok || ctx.len != pl.size || memcmp(sha, pl.sha, 32) != 0) {
        free(img);
        fail("C5: the download %s.", f.ok ? "does not match the ticket" : f.error);
        return false;
    }

    const bool ok = sendImageToC5(img, pl.size, pl.sha, "app");
    free(img);
    return ok;
}

// After Finish the C5 restarts; it is back when it answers with the new version, kept.
bool waitC5Back(const char* version) {
    setStep("C5: restarting");
    vTaskDelay(pdMS_TO_TICKS(3000));
    const uint32_t t0 = millis();
    PeerOta peer{};
    while (millis() - t0 < 90000) {
        if (askInfo(peer, 2000)) {
            if (ft::compareVersions(peer.version, version) != 0) {
                fail("C5: the new app did not start; it went back to %s.", peer.version);
                return false;
            }
            if (!peer.pending) return true;  // it runs the new app and has kept it
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    fail("C5: it did not come back after the update.");
    return false;
}

bool installS3(Net net) {
    const AppPlan& pl = S->planS3;
    Writer w;
    uint8_t code = writerBegin(w, pl.size, pl.sha);
    if (code != ol::Ok) {
        fail("S3: it cannot open its free slot (%u).", code);
        return false;
    }
    setStep(net == Net::Lan ? "S3: downloading through the C5" : "S3: downloading", 0, pl.size);
    const https::Result f = https::get(
        transportFor(net), pl.url,
        [](const uint8_t* d, size_t n, void* c) {
            Writer& wr = *static_cast<Writer*>(c);
            if (writerWrite(wr, d, n) != ol::Ok) return false;
            setProgress(wr.written, wr.size);
            return true;
        },
        &w, pl.size);
    if (!f.ok) {
        writerAbort(w);
        fail("S3: the download failed: %s.", f.error);
        return false;
    }
    setStep("S3: checking the app");
    code = writerEnd(w);
    if (code != ol::Ok) {
        fail("S3: the app does not check out (%u).", code);
        return false;
    }
    return true;
}

void runInstall(Net net) {
    const bool c5 = S->planC5.go;
    const bool s3 = S->planS3.go;
    portENTER_CRITICAL(&g_mux);
    S->st.installable = false;  // used up: the next install wants a new check
    portEXIT_CRITICAL(&g_mux);
    setPhase(Phase::Installing);
    setMessage("%s", "");
    PeerOta peer{};
    if (!peerReady(net, peer)) return;  // it was there at the check: still, before the download
    if (!connect(net)) return;
    if (c5) {
        const bool ok = sendC5OverLink(net);
        if (!ok || !waitC5Back(S->planC5.version)) {
            disconnect(net);
            return;
        }
        if (net == Net::Wifi && !netscan::joined()) {  // the radio may have dropped while we waited
            if (!connect(net)) return;
        }
        postInstalled(net, kBoardC5);
        S->planC5.go = false;
        BoardStatus b = status().c5;
        strncpy(b.current, S->planC5.version, sizeof(b.current) - 1);
        b.state = Board::UpToDate;
        setBoard(true, b);
        MLOGI("update", "the C5 runs %s", S->planC5.version);
    }
    if (s3) {
        if (!installS3(net)) {
            disconnect(net);
            return;
        }
        postInstalled(net, kBoardS3);
        disconnect(net);
        setMessage("Restarting into %s.", S->planS3.version);
        setPhase(Phase::Restarting);
        MLOGI("update", "restarting into %s", S->planS3.version);
        vTaskDelay(pdMS_TO_TICKS(1500));
        ESP.restart();
    }
    disconnect(net);
    portENTER_CRITICAL(&g_mux);
    S->st.availableAtStart = false;
    portEXIT_CRITICAL(&g_mux);
    setMessage("Done: the C5 runs %s.", S->planC5.version);
    setPhase(Phase::Checked);
}

// A link test: a pattern of `kb` KB sent to the C5's free slot like an app. The C5 writes and hashes it all,
// then refuses it at the end (not an app), so its boot slot does not change. Measures the link.
void runLinkTest(uint32_t kb) {
    setPhase(Phase::Installing);
    setMessage("%s", "");
    const uint32_t size = kb * 1024;
    uint8_t* img = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
    if (!img) {
        fail("No memory for the test.");
        return;
    }
    uint32_t x = 0x9E3779B9u;
    for (uint32_t i = 0; i < size; ++i) {  // every byte value, the link's flags included
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        img[i] = static_cast<uint8_t>(x);
    }
    img[0] = 0xE9;  // an app image's first byte: the C5's writer checks it on the first piece
    uint8_t sha[32];
    mbedtls_sha256(img, size, sha, 0);
    const uint32_t t0 = millis();
    uint8_t code = 0xFF;
    sendImageToC5(img, size, sha, "test", &code);
    free(img);
    const uint32_t ms = millis() - t0;
    // The expected end: the C5 took and hashed every byte, then its image check refused it.
    if (code == ol::ImageInvalid) {
        setMessage("Link test: %lu KB in %lu s (%lu B/s), all taken; refused at the end as expected.",
                   static_cast<unsigned long>(kb), static_cast<unsigned long>(ms / 1000),
                   static_cast<unsigned long>(ms ? static_cast<uint64_t>(size) * 1000 / ms : 0));
        setPhase(Phase::Checked);
    } else {
        fail("Link test: ended with code %u after %lu s.", code, static_cast<unsigned long>(ms / 1000));
    }
    MLOGI("update", "%s", status().message);
}

struct JobArgs {
    Kind kind;
    Net net;
    uint32_t kb;
};
JobArgs g_job{};

void jobTask(void*) {
    const JobArgs j = g_job;
    keepawake::hold(&g_job);  // no stand-by in the middle
    if (j.kind == Kind::Install)
        runInstall(j.net);
    else if (j.kind == Kind::LinkTest)
        runLinkTest(j.kb);
    else if (j.kind == Kind::Scan)
        runScan();
    else if (j.kind == Kind::Join)
        runJoin();
    else
        runCheck(j.net, j.kind == Kind::CheckAtStart);
    keepawake::release(&g_job);
    g_busy = false;
    vTaskDelete(nullptr);
}

bool startJob(Kind kind, Net net, uint32_t kb = 0) {
    if (g_busy) return false;
    g_busy = true;
    g_job = {kind, net, kb};
    portENTER_CRITICAL(&g_mux);
    S->st.net = net;
    S->st.step[0] = '\0';
    S->st.done = S->st.total = 0;
    portEXIT_CRITICAL(&g_mux);
    // Internal RAM for the stack: the flash writes turn the PSRAM cache off. TLS wants it deep.
    if (xTaskCreatePinnedToCore(jobTask, "update", 12288, nullptr, 1, nullptr, 0) != pdPASS) {
        g_busy = false;
        return false;
    }
    return true;
}

// ---- settings ----

Net g_net = Net::Wifi;
bool g_atStart = false;
bool g_startChecked = false;

void load() {
    Preferences p;
    if (p.begin(kPrefs, true)) {
        g_net = p.getUChar("net", 0) == 1 ? Net::Lan : Net::Wifi;
        g_atStart = p.getBool("atstart", false);
        p.end();
    }
}

void save() {
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putUChar("net", g_net == Net::Lan ? 1 : 0);
        p.putBool("atstart", g_atStart);
        p.end();
    }
}

const char* boardText(Board b) {
    switch (b) {
        case Board::UpToDate: return "up to date";
        case Board::Available: return "newer version";
        case Board::NeedsPc: return "install from the PC";
        case Board::NotReleased: return "no released version";
        case Board::Missing: return "not answering";
        case Board::Error: return "check failed";
        default: return "not checked";
    }
}

const char* phaseText(Phase p) {
    switch (p) {
        case Phase::Connecting: return "connecting";
        case Phase::Checking: return "checking";
        case Phase::Checked: return "checked";
        case Phase::Installing: return "installing";
        case Phase::Restarting: return "restarting";
        case Phase::Failed: return "failed";
        default: return "idle";
    }
}

void printBoard(Output& out, const char* name, const BoardStatus& b) {
    out.printf("  %s  runs %s; %s", name, b.current[0] ? b.current : "?", boardText(b.state));
    if (b.latest[0]) out.printf(" (released %s)", b.latest);
    if (b.reason[0]) out.printf(": %s", b.reason);
    out.printf("\r\n");
}

void cmdUpdate(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc > 1 ? argv[1] : "";
    if (strcmp(sub, "check") == 0 || strcmp(sub, "install") == 0) {
        Net n = g_net;
        if (argc > 2) n = strcmp(argv[2], "lan") == 0 ? Net::Lan : Net::Wifi;
        const bool ok = strcmp(sub, "check") == 0 ? startCheck(n) : startInstall();
        out.printf(ok ? "  started: 'update' shows how it goes\r\n"
                      : "  not started: a job is running, or nothing to install (check first)\r\n");
        return;
    }
    if (strcmp(sub, "net") == 0 && argc > 2) {
        setNet(strcmp(argv[2], "lan") == 0 ? Net::Lan : Net::Wifi);
        out.printf("  network: %s\r\n", g_net == Net::Lan ? "cable (the C5's Ethernet)" : "Wi-Fi");
        return;
    }
    if (strcmp(sub, "auto") == 0 && argc > 2) {
        setCheckAtStart(strcmp(argv[2], "on") == 0);
        out.printf("  check at start: %s\r\n", g_atStart ? "on" : "off");
        return;
    }
    if (strcmp(sub, "slots") == 0) {
        printOwnSlots(out);
        return;
    }
    if (strcmp(sub, "linktest") == 0) {
        const uint32_t kb = argc > 2 ? static_cast<uint32_t>(atoi(argv[2])) : 256;
        if (kb < 1 || kb > 3072 || !c5::available()) {
            out.printf("  usage: update linktest [KB, 1-3072] (needs the C5)\r\n");
            return;
        }
        out.printf(startJob(Kind::LinkTest, g_net, kb) ? "  started: 'update' shows how it goes\r\n"
                                                       : "  not started: a job is running\r\n");
        return;
    }
    if (sub[0] != '\0') {
        out.printf("  usage: update [check [wifi|lan] | install | net wifi|lan | auto on|off | slots | linktest [KB]]\r\n");
        return;
    }
    const Status s = status();
    out.printf("  network    %s; check at start %s\r\n", g_net == Net::Lan ? "cable (C5)" : "Wi-Fi",
               g_atStart ? "on" : "off");
    out.printf("  state      %s%s%s\r\n", phaseText(s.phase), s.step[0] && busy() ? ": " : "",
               busy() ? s.step : "");
    if (busy() && s.total) out.printf("  progress   %lu / %lu\r\n", static_cast<unsigned long>(s.done),
                                      static_cast<unsigned long>(s.total));
    printBoard(out, "S3", s.s3);
    printBoard(out, "C5", s.c5);
    if (s.message[0]) out.printf("  %s\r\n", s.message);
}

}  // namespace

// ---- the API ----

Status status() {
    Status s{};
    if (S == nullptr) return s;
    portENTER_CRITICAL(&g_mux);
    s = S->st;
    portEXIT_CRITICAL(&g_mux);
    return s;
}

bool busy() { return g_busy; }

bool startCheck(Net net) { return S != nullptr && startJob(Kind::Check, net); }

bool startInstall() {
    if (S == nullptr) return false;
    const Status s = status();
    if (s.phase != Phase::Checked || !s.installable) return false;
    return startJob(Kind::Install, s.net);
}

bool startScan() { return S != nullptr && startJob(Kind::Scan, g_net); }

int scanCount() {
    if (S == nullptr) return 0;
    portENTER_CRITICAL(&g_mux);
    const int n = S->netCount;
    portEXIT_CRITICAL(&g_mux);
    return n;
}

bool scanAt(int i, WifiNet& out) {
    if (S == nullptr) return false;
    portENTER_CRITICAL(&g_mux);
    const bool ok = i >= 0 && i < S->netCount;
    if (ok) out = S->nets[i];
    portEXIT_CRITICAL(&g_mux);
    return ok;
}

void forgetWifiTry() {
    if (S == nullptr || g_busy) return;
    setWifi(WifiState::Unknown, "%s", "");
}

bool startJoin(const char* ssid, const char* pass) {
    if (S == nullptr || g_busy || ssid == nullptr || ssid[0] == '\0') return false;
    portENTER_CRITICAL(&g_mux);
    snprintf(S->joinSsid, sizeof(S->joinSsid), "%s", ssid);
    snprintf(S->joinPass, sizeof(S->joinPass), "%s", pass ? pass : "");
    portEXIT_CRITICAL(&g_mux);
    return startJob(Kind::Join, Net::Wifi);
}

Net net() { return g_net; }
void setNet(Net n) {
    g_net = n;
    save();
}
bool checkAtStart() { return g_atStart; }
void setCheckAtStart(bool on) {
    g_atStart = on;
    save();
}
const char* pcInstallUrl() { return kPcUrl; }

namespace detail {

void mainBegin(CommandTable& commands) {
    S = static_cast<State*>(heap_caps_calloc(1, sizeof(State), MALLOC_CAP_SPIRAM));
    if (S == nullptr) {
        MLOGE("update", "no memory: the update is off");
        return;
    }
    load();
    S->st.net = g_net;
    strncpy(S->st.s3.current, MANTIS_VERSION_FULL, sizeof(S->st.s3.current) - 1);
    linkota::setHandler(onFrame);
    WiFi.onEvent(onStaDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    commands.add({"update", "[check [wifi|lan] | install | net wifi|lan | auto on|off | slots | linktest [KB]]",
                  "the update over the air from smartilab.it, both boards", cmdUpdate, nullptr});
}

void openUpdatesPage() { ui::openScreenTitled("Updates"); }

// The check at start: once, a while after the start, if it is on and the chosen network can be had - and
// only while the menu is shown, so it does not take the Wi-Fi radio or the C5's bus from a tool in use.
// It waits for the C5 on the link: after a power-off the C5 wakes a few seconds after the S3, and on a
// device still being built it is not there, so no check runs and no update is offered.
// When it finds a new version it asks, once, over the menu: Yes opens the Updates page, No does nothing.
void mainLoop() {
    static bool asked = false;
    if (S != nullptr && !asked && !g_busy && ui::onMenu()) {
        const Status s = status();
        if (s.availableAtStart) {
            asked = true;
            char release[40], current[40];
            const BoardStatus& b = s.s3.state == Board::Available ? s.s3 : s.c5;  // the board that is behind
            snprintf(release, sizeof(release), "New release: %s", b.latest);
            snprintf(current, sizeof(current), "Current: %.*s", static_cast<int>(strcspn(b.current, "+")), b.current);
            ui::ask("New version available", release, current, "Update now?", "Yes", "No", openUpdatesPage);
        }
    }
    if (S == nullptr || g_startChecked || !g_atStart || millis() < kCheckAtStartMs || !ui::onMenu() || g_busy)
        return;
    if (c5::available() && !c5::linkUp()) return;
    g_startChecked = true;
    if (g_net == Net::Wifi && !netscan::hasCreds()) return;
    if (g_net == Net::Lan && !c5::available()) return;
    startJob(Kind::CheckAtStart, g_net);
}

}  // namespace detail

}  // namespace mantis::fwupdate

#endif  // MANTIS_HAS_DISPLAY
