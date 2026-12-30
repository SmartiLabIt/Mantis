// Mantis - tool "update": the S3's side - the checks, the installs, the settings. See fwupdate.h.
//
// The S3 drives the update, as it has the screen and the buttons; the C5 is the device's way to
// smartilab.it, for both boards: its Wi-Fi (2.4 or 5 GHz) or its cable. A job (a check, an install, a scan
// of the networks, a test of one) runs on a task of its own; the screen and the console read a copy of
// the status. The S3 talks to the C5 with the frames of mantis_otalink.h; the answers arrive on the main
// loop (the link's handler) and are left in a mailbox the job waits on.
//
// The ticket of each board is checked here before anything is written: the signature (Ed25519, the
// console's public key below), the product, the board, the chip, a newer version, the same partition
// table and a size that fits the free slot. Only the app is written, into the free slot; the bootloader,
// the table and the settings are never touched over the air. An install goes in three steps:
//  1. both new apps are written and checked, nothing is set to start: the C5 downloads its own into its
//     free slot (Fetch); it downloads the S3's and holds it (Get), the S3 takes it over the link at the
//     fastest speed that holds (Speed, Pull), checks it against its ticket and writes it into its own
//     free slot. A failure here changes nothing;
//  2. the C5's new app is set to start (Commit) and the C5 comes back with it, on trial; then the S3's,
//     and the S3 restarts;
//  3. the S3 keeps its new app once it runs with the C5 at the same version, and has the C5 keep its own
//     (Keep). A new app that does not get there goes back, and takes the other board's back (Revert, or
//     the C5's EN line): see "keeping the new apps" below and fwupdate.cpp.
// Both or none: no check and no install without the C5 answering on the link, so a device still being
// wired never updates its S3 alone, and the two boards run one version.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>
#include <Ed25519.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_wifi_types.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mbedtls/sha256.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/keepawake.h"
#include "core/log.h"
#include "hal/hal.h"
#include "mantis_fwticket.h"
#include "mantis_otalink.h"
#include "mantis_otatrial.h"
#include "mantis_version.h"
#include "tools/fwupdate/fwupdate.h"
#include "tools/fwupdate/fwupdate_internal.h"
#include "tools/link/link.h"
#include "tools/netscan/netscan.h"
#include "tools/wifiscan/wifiscan.h"
#include "ui/ui.h"

namespace mantis::fwupdate {

namespace ol = mantis::otalink;
namespace ot = mantis::otatrial;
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
constexpr uint32_t kProveMs = 10000;   // a new S3 app is kept once its main loop has run this long, with the C5
constexpr uint32_t kTrialMs = 120000;  // and goes back if it has not got there by then
// The link's speeds for the S3's app, tried in turn: the first that holds is used (the board's own if none).
// Measured on the device's wiring with `update linktest` (0.1.7), with the Updates page open and drawing:
// 2 Mbaud carried 11 MB with no frame lost (130 KB/s), 3 Mbaud 6 MB (183 KB/s). (Before the link's
// receive interrupt came at 32 bytes in the FIFO, the page's drawing made both lose frames.) 2 Mbaud, then
// 921600 if that does not hold.
constexpr uint32_t kFastBauds[] = {2000000, 921600};
constexpr uint8_t kBurstFast = 14;     // pieces per Pull at a fast speed: they fit the link's receive buffer
constexpr uint8_t kBurstOwn = 4;       // and at the board's own
constexpr uint32_t kPieceWaitMs = 400; // a burst with no new piece for this long is asked again from where it stopped
constexpr size_t kWriteChunk = 4096;   // the S3's app goes to the flash this much at a time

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
    uint32_t capsSeq;
    uint32_t caps;
    uint32_t fetchSeq;
    uint32_t fetchDone, fetchTotal;
    // A Pull: the pieces go straight to `pullDst` in order; a damaged one or one out of order is left out
    // and asked again.
    uint8_t* pullDst;
    uint32_t pullLen;
    uint32_t pullNext;    // the bytes so far, in order
    uint32_t pullPieces;  // pieces taken
    uint32_t pullBadCrc;  // pieces whose CRC-32 did not check out
    uint32_t pullGaps;    // pieces after one that was lost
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

// A piece of a Pull: checked here (its CRC-32), then put in its place if it is the next one.
void onPiece(const uint8_t* p, uint8_t len) {
    if (len < 9) return;
    const uint32_t off = ol::get32(p + 1);
    const size_t n = len - 9;
    if (n == 0) return;  // the end: nothing more to take
    const bool whole = ol::crc32(p + 9, n) == ol::get32(p + 5);
    portENTER_CRITICAL(&g_mux);
    Mail& m = S->mail;
    if (m.pullDst != nullptr) {
        if (!whole) {
            ++m.pullBadCrc;
        } else if (off != m.pullNext) {
            if (off > m.pullNext) ++m.pullGaps;  // one before it was lost: the job asks again from there
        } else if (off + n <= m.pullLen) {
            memcpy(m.pullDst + off, p + 9, n);
            m.pullNext = off + static_cast<uint32_t>(n);
            ++m.pullPieces;
        }
    }
    portEXIT_CRITICAL(&g_mux);
}

void onFrame(const uint8_t* p, uint8_t len) {
    if (p[0] == ol::PullData) {
        onPiece(p, len);
        return;
    }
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
        case ol::CapsInfo:
            if (len >= 5) {
                S->mail.caps = ol::get32(p + 1);
                ++S->mail.capsSeq;
            }
            break;
        case ol::FetchProgress:
            if (len >= 9) {
                S->mail.fetchDone = ol::get32(p + 1);
                S->mail.fetchTotal = ol::get32(p + 5);
                ++S->mail.fetchSeq;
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

// A short operation and its Status: sent again while the C5 answers Busy (its last job winding down).
// 0xFF if it never answered.
uint8_t ask(const uint8_t* p, size_t n, uint32_t waitMs, uint32_t* value = nullptr, char* msg = nullptr,
            size_t msgCap = 0) {
    for (int t = 0; t < kTries; ++t) {
        const uint32_t since = seqOf(S->mail.statusSeq);
        sendOp(p, n);
        uint8_t code = 0xFF;
        if (!waitStatus(p[0], since, waitMs, &code, value, msg, msgCap)) continue;
        if (code != ol::Busy) return code;
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    return 0xFF;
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

bool parseInfo(const uint8_t* p, size_t n, PeerOta& out) {
    if (n < 41 || p[0] != ol::Info || p[1] != ol::kProto) return false;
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

// The last Info in the mailbox.
bool lastInfo(PeerOta& out) {
    uint8_t p[160];
    uint8_t n;
    portENTER_CRITICAL(&g_mux);
    n = S->mail.infoLen;
    memcpy(p, S->mail.info, n);
    portEXIT_CRITICAL(&g_mux);
    return parseInfo(p, n, out);
}

bool askInfo(PeerOta& out, uint32_t timeoutMs) {
    const uint32_t since = seqOf(S->mail.infoSeq);
    const uint8_t hello = ol::Hello;
    sendOp(&hello, 1);
    if (!waitSeq(S->mail.infoSeq, since, timeoutMs)) return false;
    return lastInfo(out);
}

bool askInfoTries(PeerOta& out) {
    for (int t = 0; t < 3; ++t)
        if (askInfo(out, 3000)) return true;
    return false;
}

// What the C5 can do beyond the frozen operations: 0 from a C5 older than 0.1.7, which does not answer Caps.
uint32_t askCaps(uint32_t waitMs = 1500) {
    const uint32_t since = seqOf(S->mail.capsSeq);
    const uint8_t op = ol::Caps;
    sendOp(&op, 1);
    if (!waitSeq(S->mail.capsSeq, since, waitMs)) return 0;
    portENTER_CRITICAL(&g_mux);
    const uint32_t caps = S->mail.caps;
    portEXIT_CRITICAL(&g_mux);
    return caps;
}

// Before anything else: the C5 must answer (the two boards update together, and the C5 is the way to the
// internet), with a version that reaches smartilab.it for both. `quiet`: no Failed phase (a network test).
bool c5Ready(Net net, PeerOta& out, bool quiet = false) {
    if (!c5::available()) {
        if (!quiet) fail("The update needs the C5: it reaches smartilab.it for both boards.");
        return false;
    }
    setStep("C5: asking its version");
    if (!askInfoTries(out)) {
        if (net == Net::Lan) setCable(Cable::NoC5);
        if (!quiet) fail("The C5 does not answer: the two boards update together.");
        return false;
    }
    if (!(askCaps() & ol::kCapNet)) {
        if (!quiet) fail("The C5 runs %.20s, too old for this update: install it on both boards from the PC.",
                         out.version);
        return false;
    }
    return true;
}

uint8_t viaOf(Net net) { return net == Net::Lan ? 1 : 0; }

// The Wi-Fi network for the C5 (WifiCreds). True when it took it.
bool sendCreds(const char* ssid, const char* pass) {
    uint8_t p[1 + 33 + 65];
    size_t n = 0;
    p[n++] = ol::WifiCreds;
    const char* creds[2] = {ssid, pass};
    const size_t caps[2] = {32, 64};
    for (int i = 0; i < 2; ++i) {
        const size_t m = strnlen(creds[i], caps[i]);
        memcpy(p + n, creds[i], m);
        n += m;
        p[n++] = '\0';
    }
    const uint8_t code = ask(p, n, 3000);
    memset(p, 0, sizeof(p));
    return code == ol::Ok;
}

// The network of the job: over Wi-Fi, the saved network goes to the C5.
bool giveNetwork(Net net) {
    if (net == Net::Lan) return true;
    if (!netscan::hasCreds()) {
        setWifi(WifiState::Failed, "No Wi-Fi network chosen");
        fail("Choose a Wi-Fi network first.");
        return false;
    }
    if (!sendCreds(netscan::savedSsid(), netscan::savedPass())) {
        fail("The C5 did not take the Wi-Fi network.");
        return false;
    }
    return true;
}

// The C5 lets go of what the job took: the network it joined or brought up, the body it held.
void c5Leave() {
    const uint8_t op = ol::Leave;
    ask(&op, 1, 3000);
}

// ---- requests through the C5 ----

// The C5's answer to a request: `code` (otalink::Code), `value` (a length, or an HTTP status), `msg`.
struct Answer {
    bool answered;
    uint8_t code;
    uint32_t value;
    char msg[56];
};

// What a failed answer says, for the screen.
const char* answerText(const Answer& a, const char* otherwise) {
    if (!a.answered) return "the C5 stopped answering";
    if (a.code == ol::NotStarted) return "the C5 has no record of its download";
    return a.msg[0] ? a.msg : otherwise;
}

// A request whose answer comes after a while (Fetch, Get): the C5's progress shown on the current step
// against `expect` (0 = not shown), and `checkingStep` once it has it all. Sent again while the C5 is busy.
Answer request(const uint8_t* p, size_t n, uint32_t expect, const char* checkingStep) {
    Answer a{};
    for (int t = 0; t < kTries; ++t) {
        const uint32_t since = seqOf(S->mail.statusSeq);
        uint32_t lastSeq = seqOf(S->mail.fetchSeq);
        sendOp(p, n);
        const uint32_t t0 = millis();
        uint32_t moved = t0;
        bool got = false;
        while (!got) {
            if (waitStatus(p[0], since, 300, &a.code, &a.value, a.msg, sizeof(a.msg))) {
                got = true;
                break;
            }
            const uint32_t seq = seqOf(S->mail.fetchSeq);
            if (seq != lastSeq) {
                lastSeq = seq;
                moved = millis();
                portENTER_CRITICAL(&g_mux);
                const uint32_t done = S->mail.fetchDone;
                portEXIT_CRITICAL(&g_mux);
                if (expect > 0 && done >= expect && checkingStep) setStep(checkingStep);
                else if (expect > 0) setProgress(done, expect);
            }
            // Joining the network comes before the first progress: a minute is ample.
            if (millis() - moved > 60000 || millis() - t0 > 600000) {
                a.answered = false;
                snprintf(a.msg, sizeof(a.msg), "the C5 stopped answering");
                return a;
            }
        }
        a.answered = true;
        if (a.code != ol::Busy) return a;
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    return a;
}

// Fetch or Get: via(1) size(4) sha256(32) url NUL, into `p` (250 bytes). Its length.
size_t jobFrame(uint8_t* p, uint8_t op, Net net, const char* url, uint32_t size, const uint8_t* sha) {
    const size_t ul = strnlen(url, 250 - 39);
    p[0] = op;
    p[1] = viaOf(net);
    ol::put32(p + 2, size);
    if (sha) memcpy(p + 6, sha, 32);
    else memset(p + 6, 0, 32);
    memcpy(p + 38, url, ul);
    p[38 + ul] = '\0';
    return 38 + ul + 1;
}

Answer download(uint8_t op, Net net, const char* url, uint32_t size, const uint8_t* sha, uint32_t expect,
                const char* checkingStep) {
    uint8_t p[250];
    const size_t n = jobFrame(p, op, net, url, size, sha);
    return request(p, n, expect, checkingStep);
}

// The outcome of a job the C5 was given earlier (Fetch, Get, Post), asked for again (Again): the S3 may have
// lost it, as what arrives on the link while the S3 writes its flash is lost. Busy: it still runs, and its
// end comes as a Status of its own (asked again every 5 s, should that one be lost too). The C5's progress on
// the current step, against `expect`.
Answer awaitJob(uint8_t op, uint32_t expect, const char* checkingStep) {
    Answer a{};
    uint32_t lastSeq = seqOf(S->mail.fetchSeq);
    const uint32_t t0 = millis();
    uint32_t moved = t0;
    for (;;) {
        uint32_t since = seqOf(S->mail.statusSeq);
        const uint8_t q[2] = {ol::Again, op};
        sendOp(q, sizeof(q));
        const uint32_t asked = millis();
        while (millis() - asked < 5000) {
            uint8_t code = 0xFF;
            uint32_t value = 0;
            char msg[56] = "";
            if (waitStatus(op, since, 200, &code, &value, msg, sizeof(msg))) {
                since = seqOf(S->mail.statusSeq);
                moved = millis();
                if (code != ol::Busy) {
                    a.answered = true;
                    a.code = code;
                    a.value = value;
                    memcpy(a.msg, msg, sizeof(a.msg));
                    return a;
                }
            }
            const uint32_t seq = seqOf(S->mail.fetchSeq);
            if (seq != lastSeq) {
                lastSeq = seq;
                moved = millis();
                portENTER_CRITICAL(&g_mux);
                const uint32_t done = S->mail.fetchDone;
                portEXIT_CRITICAL(&g_mux);
                if (expect > 0 && done >= expect && checkingStep) setStep(checkingStep);
                else if (expect > 0) setProgress(done, expect);
            }
            if (millis() - moved > 60000 || millis() - t0 > 600000) {
                snprintf(a.msg, sizeof(a.msg), "the C5 stopped answering");
                return a;
            }
        }
    }
}

struct PullStats {
    uint32_t asked;   // Pull requests
    uint32_t again;   // of those, for pieces already asked once
    uint32_t badCrc;
    uint32_t gaps;
    uint32_t waitMs;  // from the requests to their first piece, all together
    uint32_t flowMs;  // from the first piece of a burst to its last, all together
};

// The body the C5 holds, taken over the link into `dst`: bursts of pieces, each checked (CRC-32) and put in
// its place; a piece lost or damaged is asked again with what follows it. At a fast speed that stops
// holding, the link goes back to the board's own and the transfer goes on from where it was (unless
// `stayFast`, for the link test). Progress on the current step.
bool pullInto(uint8_t* dst, uint32_t len, PullStats* stats, bool showProgress, bool stayFast = false) {
    portENTER_CRITICAL(&g_mux);
    S->mail.pullDst = dst;
    S->mail.pullLen = len;
    S->mail.pullNext = 0;
    S->mail.pullPieces = 0;
    S->mail.pullBadCrc = 0;
    S->mail.pullGaps = 0;
    portEXIT_CRITICAL(&g_mux);
    PullStats st{};
    uint32_t next = 0;
    int idle = 0;
    bool ok = true;
    while (next < len) {
        const bool fast = linkota::baud() != linkota::ownBaud();
        const uint8_t burst = fast ? kBurstFast : kBurstOwn;
        const uint32_t start = next;
        const uint32_t pieces0 = seqOf(S->mail.pullPieces);
        uint8_t q[6] = {ol::Pull};
        ol::put32(q + 1, start);
        q[5] = burst;
        sendOp(q, sizeof(q));
        ++st.asked;
        uint32_t seen = pieces0;
        const uint32_t sentAt = millis();
        uint32_t last = sentAt;
        uint32_t firstAt = 0;
        for (;;) {
            vTaskDelay(1);
            portENTER_CRITICAL(&g_mux);
            const uint32_t pieces = S->mail.pullPieces;
            next = S->mail.pullNext;
            portEXIT_CRITICAL(&g_mux);
            if (pieces != seen) {
                seen = pieces;
                last = millis();
                if (firstAt == 0) firstAt = last;
            }
            if (pieces - pieces0 >= burst || next >= len) break;
            if (millis() - last > kPieceWaitMs) break;  // one lost on the way: ask again from where it stopped
        }
        if (firstAt != 0) {
            st.waitMs += firstAt - sentAt;
            st.flowMs += last - firstAt;
        }
        if (next < len && seen - pieces0 < burst) ++st.again;
        if (next == start) {
            ++idle;
            if (fast && !stayFast && idle >= 3) {
                MLOGW("update", "the link does not hold %lu baud: back to %lu",
                      static_cast<unsigned long>(linkota::baud()), static_cast<unsigned long>(linkota::ownBaud()));
                uint8_t sp[5] = {ol::Speed};
                ol::put32(sp + 1, linkota::ownBaud());
                sendOp(sp, sizeof(sp));  // the C5 also goes back by itself after 3 s with no frame
                linkota::setBaud(linkota::ownBaud());
                vTaskDelay(pdMS_TO_TICKS(3500));
                idle = 0;
            } else if (idle >= kTries) {
                ok = false;
                break;
            }
        } else {
            idle = 0;
        }
        if (showProgress) setProgress(next, len);
    }
    portENTER_CRITICAL(&g_mux);
    S->mail.pullDst = nullptr;
    st.badCrc = S->mail.pullBadCrc;
    st.gaps = S->mail.pullGaps;
    portEXIT_CRITICAL(&g_mux);
    if (stats) *stats = st;
    return ok;
}

// The link at `baud` for a transfer, both boards together. True if it holds: three round trips come back
// whole at the new speed. Otherwise the link is back at the board's own speed (the C5 goes back by itself
// after 3 s with no frame).
bool linkAt(uint32_t baud) {
    const uint32_t own = linkota::ownBaud();
    if (linkota::baud() == baud) return true;
    uint8_t p[5] = {ol::Speed};
    ol::put32(p + 1, baud);
    const uint32_t since = seqOf(S->mail.statusSeq);
    sendOp(p, sizeof(p));
    uint8_t code = 0xFF;
    const bool agreed = waitStatus(ol::Speed, since, 1500, &code, nullptr, nullptr, 0) && code == ol::Ok;
    if (agreed) {
        linkota::setBaud(baud);
        vTaskDelay(pdMS_TO_TICKS(20));
        bool holds = true;
        for (int i = 0; i < 3 && holds; ++i) holds = askCaps(500) != 0;
        if (holds) return true;
    }
    linkota::setBaud(own);
    if (agreed) vTaskDelay(pdMS_TO_TICKS(3500));
    MLOGW("update", "the link did not hold %lu baud", static_cast<unsigned long>(baud));
    return false;
}

// The fastest speed that holds, of kFastBauds; the board's own if none.
uint32_t linkFast() {
    for (uint32_t b : kFastBauds)
        if (linkAt(b)) return b;
    return linkota::ownBaud();
}

// Back to the board's own speed, both boards.
void linkOwn() {
    const uint32_t own = linkota::ownBaud();
    if (linkota::baud() == own) return;
    uint8_t p[5] = {ol::Speed};
    ol::put32(p + 1, own);
    const uint32_t since = seqOf(S->mail.statusSeq);
    sendOp(p, sizeof(p));
    uint8_t code = 0xFF;
    const bool agreed = waitStatus(ol::Speed, since, 1000, &code, nullptr, nullptr, 0) && code == ol::Ok;
    linkota::setBaud(own);
    if (!agreed) vTaskDelay(pdMS_TO_TICKS(3500));  // the C5 goes back by itself
}

// A short body (a ticket, the key) the C5 downloads, taken whole into `buf` and ended with a NUL.
bool fetchSmall(Net net, const char* url, char* buf, size_t cap, Answer& a) {
    a = download(ol::Get, net, url, static_cast<uint32_t>(cap - 1), nullptr, 0, nullptr);
    if (!a.answered || a.code != ol::Ok) return false;
    const uint32_t len = a.value;
    if (len >= cap) {
        a.code = ol::BadArgs;
        snprintf(a.msg, sizeof(a.msg), "the answer is too long");
        return false;
    }
    if (!pullInto(reinterpret_cast<uint8_t*>(buf), len, nullptr, false)) {
        a.code = ol::NetError;
        snprintf(a.msg, sizeof(a.msg), "the transfer from the C5 stopped");
        return false;
    }
    buf[len] = '\0';
    return true;
}

// True when smartilab.it was not reached: a download that failed with no HTTP status (no DNS, no route, no
// TLS). Any HTTP status, even an error, means the internet works.
bool noInternet(const Answer& a) { return a.code == ol::DownloadFailed && a.value == 0; }

// What an answer says of the network, for the screen.
void noteNetwork(Net net, const Answer& a) {
    if (!a.answered) return;  // the C5 itself is the trouble
    if (net == Net::Wifi) {
        if (a.code == ol::WifiFailed) setWifi(WifiState::Failed, "%s", a.msg);
        else if (noInternet(a)) setWifi(WifiState::NoInternet, "No internet: %s", a.msg);
        else setWifi(WifiState::Online, "%s", netscan::savedSsid());
    } else {
        if (a.code == ol::NetDown) setCable(a.value ? Cable::NoAddress : Cable::NoCable);
        else setCable(Cable::Up);
    }
}

// True when the answer says the network itself is not there (the Wi-Fi did not join, no cable or address).
bool networkDown(const Answer& a) { return a.answered && (a.code == ol::WifiFailed || a.code == ol::NetDown); }

void postInstalled(Net net, const char* board) {
    char url[96];
    char body[96];
    snprintf(url, sizeof(url), "%s/installed", kApiBase);
    snprintf(body, sizeof(body), "{\"offer\":\"%s\",\"board\":\"%s\",\"kind\":\"update\"}", kProduct, board);
    uint8_t p[2 + sizeof(url) + sizeof(body)];
    size_t n = 0;
    p[n++] = ol::Post;
    p[n++] = viaOf(net);
    for (const char* s : {static_cast<const char*>(url), static_cast<const char*>(body)}) {
        const size_t m = strnlen(s, 95);
        memcpy(p + n, s, m);
        n += m;
        p[n++] = '\0';
    }
    ask(p, n, 30000);  // statistics only: a failure changes nothing
}

// ---- the tickets ----

void setReason(BoardStatus& b, Board state, const char* reason) {
    b.state = state;
    strncpy(b.reason, reason, sizeof(b.reason) - 1);
    b.reason[sizeof(b.reason) - 1] = '\0';
}

// Asks for the ticket of `board` through the C5, checks it, and says what it means for a board that runs
// `current`. The C5's answer in `a` (the network's state).
void checkBoard(Net net, const char* board, const char* chip, const char* current, bool capable, uint32_t slotSize,
                const uint8_t table[32], BoardStatus& bs, AppPlan& plan, Answer& a) {
    plan = AppPlan{};
    char* body = static_cast<char*>(heap_caps_malloc(8192, MALLOC_CAP_SPIRAM));
    uint8_t* data = static_cast<uint8_t*>(heap_caps_malloc(6144, MALLOC_CAP_SPIRAM));
    ft::Ticket* t = static_cast<ft::Ticket*>(heap_caps_malloc(sizeof(ft::Ticket), MALLOC_CAP_SPIRAM));
    a = Answer{};
    if (!body || !data || !t) {
        setReason(bs, Board::Error, "no memory");
        free(body);
        free(data);
        free(t);
        return;
    }
    char url[160];
    snprintf(url, sizeof(url), "%s/update/%s/%s", kApiBase, kProduct, board);
    body[0] = '\0';
    const bool got = fetchSmall(net, url, body, 8192, a);
    do {
        if (!got) {
            if (a.answered && a.code == ol::DownloadFailed && a.value == 404) setReason(bs, Board::NotReleased, "");
            else setReason(bs, Board::Error, answerText(a, "no answer"));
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

// The networks the device can use: the C5 scans both bands (2.4 and 5 GHz) and joins the one chosen for the
// update. One row per name, the strongest first; "5 GHz" for a name heard on 5 GHz only.
void runScan() {
    setWifi(WifiState::Scanning, "Looking for networks...");
    if (!c5::available() || !c5::linkUp()) {
        setWifi(WifiState::Failed, "The C5 does not answer");
        return;
    }
    const uint32_t since = c5::wifiDoneMs();
    c5::requestWifi();
    const uint32_t t0 = millis();
    while (c5::wifiDoneMs() == since && millis() - t0 < 25000) vTaskDelay(pdMS_TO_TICKS(100));
    if (c5::wifiDoneMs() == since) {
        setWifi(WifiState::Failed, "The C5's scan did not finish");
        return;
    }
    uint8_t count = 0;
    WifiNet nets[24];
    for (int i = 0; i < wifiscan::count(); ++i) {
        const wifiscan::Network& w = wifiscan::at(i);
        if (w.ssid[0] == '\0') continue;  // hidden networks: no name to show
        const bool five = w.channel > 14;
        int k = 0;
        while (k < count && strcmp(nets[k].ssid, w.ssid) != 0) ++k;
        if (k < count) {  // the same name again (another access point, or the other band): keep the stronger
            if (w.rssi > nets[k].rssi) nets[k].rssi = w.rssi;
            if (!five) nets[k].band5 = false;
            continue;
        }
        // A full list keeps the strongest: the C5 may hear many more names than the 24 rows (its scan holds
        // wifiscan::kMaxNetworks), and the network wanted is near.
        int slot = count;
        if (count >= 24) {
            slot = 0;
            for (int j = 1; j < count; ++j)
                if (nets[j].rssi < nets[slot].rssi) slot = j;
            if (w.rssi <= nets[slot].rssi) continue;
        } else {
            ++count;
        }
        snprintf(nets[slot].ssid, sizeof(nets[slot].ssid), "%s", w.ssid);
        nets[slot].rssi = w.rssi;
        nets[slot].open = w.auth == WIFI_AUTH_OPEN;
        nets[slot].band5 = five;
    }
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
    setWifi(WifiState::Scanned, "%u network%s found", count, count == 1 ? "" : "s");
}

// Tries the network through the C5, end to end (it joins it and asks smartilab.it); saves it as the device's
// Wi-Fi network only if the C5 could join it. The C5 leaves it after.
void runJoin() {
    char ssid[33], pass[65];
    portENTER_CRITICAL(&g_mux);
    memcpy(ssid, S->joinSsid, sizeof(ssid));
    memcpy(pass, S->joinPass, sizeof(pass));
    memset(S->joinPass, 0, sizeof(S->joinPass));
    portEXIT_CRITICAL(&g_mux);
    setWifi(WifiState::Joining, "Connecting to %s...", ssid);
    PeerOta peer{};
    if (!c5Ready(Net::Wifi, peer, true)) {
        setWifi(WifiState::Failed, "The C5 does not answer");
    } else if (!sendCreds(ssid, pass)) {
        setWifi(WifiState::Failed, "The C5 did not take the network");
    } else {
        char key[256];
        char url[96];
        snprintf(url, sizeof(url), "%s/update-key", kApiBase);
        Answer a{};
        fetchSmall(Net::Wifi, url, key, sizeof(key), a);
        if (!a.answered) {
            setWifi(WifiState::Failed, "The C5 stopped answering");
        } else if (a.code == ol::WifiFailed) {
            setWifi(WifiState::Failed, "%s", a.msg);
        } else {
            netscan::saveCreds(ssid, pass);
            if (noInternet(a)) setWifi(WifiState::NoInternet, "No internet: %s", a.msg);
            else setWifi(WifiState::Online, "%s", ssid);
        }
        c5Leave();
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
    if (!c5Ready(net, peer)) {
        setReason(c5, Board::Missing, "the C5 does not answer");
        setBoard(true, c5);
        return;
    }
    strncpy(c5.current, peer.version, sizeof(c5.current) - 1);
    setBoard(true, c5);
    if (!giveNetwork(net)) return;
    setPhase(Phase::Checking);

    setStep(net == Net::Lan ? "C5: asking smartilab.it over the cable" : "C5: asking smartilab.it over Wi-Fi");
    uint8_t table[32] = {};
    const esp_partition_t* slot = freeSlot();
    ownTableSha(table);
    Answer a{};
    checkBoard(net, kBoardS3, kChipS3, MANTIS_VERSION_FULL, slot != nullptr, slot ? slot->size : 0, table, s3,
               S->planS3, a);
    noteNetwork(net, a);
    if (networkDown(a)) {
        c5Leave();
        BoardStatus b{};
        strncpy(b.current, MANTIS_VERSION_FULL, sizeof(b.current) - 1);
        setBoard(false, b);
        if (net == Net::Wifi) fail("Wi-Fi: %s.", a.msg);
        else fail("Cable: %s.", a.msg);
        return;
    }
    setBoard(false, s3);
    checkBoard(net, kBoardC5, kChipC5, peer.version, peer.capable, peer.slotSize, peer.table, c5, S->planC5, a);
    setBoard(true, c5);
    c5Leave();

    // Both or none: a board whose check did not go through holds the other one back too.
    auto checked = [](const BoardStatus& b) { return b.state == Board::UpToDate || b.state == Board::Available; };
    if (!checked(s3) || !checked(c5)) S->planS3.go = S->planC5.go = false;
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

// Step 1 for the C5: it downloads its new app into its free slot and checks it; nothing set to start.
bool stageC5(Net net) {
    const AppPlan& pl = S->planC5;
    setStep(net == Net::Lan ? "C5: downloading its app (cable)" : "C5: downloading its app", 0, pl.size);
    const Answer a = download(ol::Fetch, net, pl.url, pl.size, pl.sha, pl.size, "C5: checking its app");
    noteNetwork(net, a);
    if (!a.answered || a.code != ol::Ok) {
        fail("C5: %s (%u).", answerText(a, "its download failed"), a.answered ? a.code : 0xFF);
        return false;
    }
    return true;
}

// Step 1 for the S3, first half: the C5 downloads the S3's new app and checks it; the S3 takes it over the
// link at the fastest speed that holds and checks it against its ticket. The app in PSRAM, or nullptr.
uint8_t* getS3App(Net net) {
    const AppPlan& pl = S->planS3;
    uint8_t* img = static_cast<uint8_t*>(heap_caps_malloc(pl.size, MALLOC_CAP_SPIRAM));
    if (img == nullptr) {
        fail("S3: no memory for its app.");
        return nullptr;
    }
    setStep("C5: downloading the S3's app", 0, pl.size);
    const Answer a = download(ol::Get, net, pl.url, pl.size, pl.sha, pl.size, "C5: checking the S3's app");
    noteNetwork(net, a);
    if (!a.answered || a.code != ol::Ok) {
        fail("C5: the S3's app: %s (%u).", answerText(a, "the download failed"), a.answered ? a.code : 0xFF);
        free(img);
        return nullptr;
    }
    setStep("S3: receiving its app", 0, pl.size);
    const uint32_t dropped0 = linkota::droppedFrames();
    const uint32_t baud = linkFast();
    const uint32_t t0 = millis();
    PullStats st{};
    const bool took = pullInto(img, pl.size, &st, true);
    const uint32_t ms = millis() - t0;
    const uint32_t endBaud = linkota::baud();
    linkOwn();
    MLOGI("update",
          "S3 app over the link: %lu bytes in %lu ms at %lu baud (ended at %lu); %lu bursts, %lu asked again, "
          "%lu failed the CRC-32, %lu after a lost one, %lu frames dropped by the link",
          static_cast<unsigned long>(pl.size), static_cast<unsigned long>(ms), static_cast<unsigned long>(baud),
          static_cast<unsigned long>(endBaud), static_cast<unsigned long>(st.asked),
          static_cast<unsigned long>(st.again), static_cast<unsigned long>(st.badCrc),
          static_cast<unsigned long>(st.gaps), static_cast<unsigned long>(linkota::droppedFrames() - dropped0));
    if (!took) {
        fail("S3: the transfer of its app from the C5 stopped.");
        free(img);
        return nullptr;
    }
    setStep("S3: checking its app");
    uint8_t sha[32];
    mbedtls_sha256(img, pl.size, sha, 0);
    if (memcmp(sha, pl.sha, 32) != 0) {
        fail("S3: its app came over the link damaged.");
        free(img);
        return nullptr;
    }
    return img;
}

// Step 1 for the S3, second half: its new app, checked, written into its free slot and checked again (the
// bootloader's own check); not set to start. Only after the transfer: while a board writes its flash, the
// bytes arriving on its link are lost.
bool writeS3App(const uint8_t* img, Writer& w, const char* step) {
    const AppPlan& pl = S->planS3;
    uint8_t* chunk = static_cast<uint8_t*>(heap_caps_malloc(kWriteChunk, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (chunk == nullptr) {
        fail("S3: no memory to write its app.");
        return false;
    }
    uint8_t code = writerBegin(w, pl.size, pl.sha);
    if (code != ol::Ok) {
        free(chunk);
        fail("S3: it cannot open its free slot (%u).", code);
        return false;
    }
    setStep(step, 0, pl.size);
    uint32_t off = 0;
    while (off < pl.size && code == ol::Ok) {
        const size_t n = pl.size - off < kWriteChunk ? pl.size - off : kWriteChunk;
        memcpy(chunk, img + off, n);  // from internal RAM: the flash write turns the PSRAM cache off
        code = writerWrite(w, chunk, n);
        off += static_cast<uint32_t>(n);
        setProgress(off, pl.size);
    }
    free(chunk);
    if (code != ol::Ok) {
        writerAbort(w);
        fail("S3: writing its app failed (%u).", code);
        return false;
    }
    code = writerEnd(w, false);
    if (code != ol::Ok) {
        fail("S3: its app does not check out (%u).", code);
        return false;
    }
    return true;
}

// The C5 back after Commit: answering with the new version, on trial. If it does not answer, it is
// restarted from its EN line: a new app that had started and not been kept gives way to the previous one at
// that start; one that had not started yet starts now. Either way the version it answers with is the one
// it runs: the new one, and the install goes on, or the previous one, and nothing was changed.
bool waitC5Back(const char* version) {
    setStep("C5: starting its new app");
    vTaskDelay(pdMS_TO_TICKS(3000));
    PeerOta peer{};
    const uint32_t t0 = millis();
    while (millis() - t0 < 60000) {
        if (askInfo(peer, 2000)) {
            if (ft::compareVersions(peer.version, version) == 0) return true;
            fail("C5: its new app did not start; it is back to %.20s. The S3 was not changed.", peer.version);
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    setStep("C5: not answering, restarting it");
    MLOGW("update", "the C5 did not come back with %s: restarting it, its previous app takes over", version);
    c5::restart();
    vTaskDelay(pdMS_TO_TICKS(3000));
    const uint32_t t1 = millis();
    bool answered = false;
    while (millis() - t1 < 30000 && !answered) answered = askInfo(peer, 2000);
    if (answered && ft::compareVersions(peer.version, version) == 0) {
        MLOGI("update", "the C5 is back with %s after its restart", version);
        return true;
    }
    fail("C5: its new app did not start; it is back to %.20s. The S3 was not changed.",
         answered ? peer.version : "its previous app");
    return false;
}

// The C5's new app, on trial, given up: the C5 restarts into its previous one.
void revertC5() {
    const uint8_t op = ol::Revert;
    if (ask(&op, 1, 3000) != ol::Ok) {
        c5::restart();  // its bootloader takes the previous app back at this start
    }
    vTaskDelay(pdMS_TO_TICKS(3000));
    PeerOta peer{};
    const uint32_t t0 = millis();
    while (millis() - t0 < 30000 && !askInfo(peer, 2000)) {
    }
}

void markTrial();  // below: the S3 watches the C5's new app until it is kept

void runInstall(Net net) {
    const bool c5go = S->planC5.go;
    const bool s3go = S->planS3.go;
    portENTER_CRITICAL(&g_mux);
    S->st.installable = false;  // used up: the next install wants a new check
    portEXIT_CRITICAL(&g_mux);
    setPhase(Phase::Installing);
    setMessage("%s", "");
    PeerOta peer{};
    if (!c5Ready(net, peer)) return;  // it was there at the check: still, before the download
    if (!giveNetwork(net)) return;

    // 1. Both new apps written and checked; nothing set to start yet. The S3's first over the link (the C5
    // downloads it, the S3 takes it); then the C5 downloads its own while the S3 writes its own.
    Writer w;
    uint8_t* img = nullptr;
    if (s3go) {
        img = getS3App(net);
        if (img == nullptr) {
            c5Leave();
            return;
        }
    }
    if (c5go && !s3go) {
        if (!stageC5(net)) {
            c5Leave();
            return;
        }
    } else if (c5go) {
        const AppPlan& pc = S->planC5;
        uint8_t f[250];
        sendOp(f, jobFrame(f, ol::Fetch, net, pc.url, pc.size, pc.sha));
        const bool wrote = writeS3App(img, w, "S3: writing its app (C5 downloading)");
        free(img);
        img = nullptr;
        if (wrote) setStep(net == Net::Lan ? "C5: downloading its app (cable)" : "C5: downloading its app", 0, pc.size);
        const Answer a = awaitJob(ol::Fetch, pc.size, "C5: checking its app");
        noteNetwork(net, a);
        if (!a.answered || a.code != ol::Ok || !wrote) {
            if (wrote) fail("C5: %s (%u).", answerText(a, "its download failed"), a.answered ? a.code : 0xFF);
            const uint8_t op = ol::Abort;  // a new app the C5 may have written stays where it is, never started
            ask(&op, 1, 3000);
            c5Leave();
            return;
        }
    } else if (s3go) {
        const bool wrote = writeS3App(img, w, "S3: writing its app");
        free(img);
        img = nullptr;
        if (!wrote) {
            c5Leave();
            return;
        }
    }
    if (c5go) postInstalled(net, kBoardC5);
    if (s3go) postInstalled(net, kBoardS3);
    c5Leave();

    // 2. The C5's new app first: the C5 comes back with it, on trial. Then the S3's.
    if (c5go) {
        setStep("C5: setting its new app to start");
        // Once: an answer lost on the way does not mean it was not done - the C5 may be restarting already.
        // What counts is the version it comes back with.
        const uint8_t op = ol::Commit;
        const uint32_t since = seqOf(S->mail.statusSeq);
        sendOp(&op, 1);
        uint8_t code = 0xFF;
        if (waitStatus(ol::Commit, since, 3000, &code, nullptr, nullptr, 0) && code != ol::Ok) {
            fail("C5: its new app cannot be set to start (%u). Nothing was changed.", code);
            return;
        }
        if (!waitC5Back(S->planC5.version)) return;
        BoardStatus b = status().c5;
        strncpy(b.current, S->planC5.version, sizeof(b.current) - 1);
        b.state = Board::UpToDate;
        setBoard(true, b);
        MLOGI("update", "the C5 runs %s, on trial", S->planC5.version);
    }
    if (s3go) {
        setStep("S3: setting its new app to start");
        if (writerCommit(w) != ol::Ok) {
            if (c5go) revertC5();
            fail("S3: its new app cannot be set to start; the C5 went back too.");
            return;
        }
        setMessage("Restarting into %s.", S->planS3.version);
        setPhase(Phase::Restarting);
        MLOGI("update", "restarting into %s", S->planS3.version);
        vTaskDelay(pdMS_TO_TICKS(1500));
        hal::restart();  // the console's output out first, then the USB leaves the bus (hal.cpp)
    }
    // 3. Only the C5 was behind: the S3, which works with it, keeps it.
    setStep("C5: keeping its new app");
    const uint8_t op = ol::Keep;
    const uint8_t code = ask(&op, 1, kAckWaitMs);
    if (code != ol::Ok) MLOGW("update", "the C5 did not answer Keep: the watch at the main loop asks again");
    markTrial();
    portENTER_CRITICAL(&g_mux);
    S->st.availableAtStart = false;
    portEXIT_CRITICAL(&g_mux);
    setMessage("Done: the C5 runs %s.", S->planC5.version);
    setPhase(Phase::Checked);
}

// The link test: the C5 holds `kb` KB of the test pattern, the S3 takes it over the link at `baud` (0 = the
// board's own) and compares it byte by byte. Counts what the link lost on the way.
void runLinkTest(uint32_t kb, uint32_t baud) {
    setPhase(Phase::Installing);
    setMessage("%s", "");
    PeerOta peer{};
    if (!c5Ready(Net::Wifi, peer)) return;
    const uint32_t size = kb * 1024;
    uint8_t* img = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
    uint8_t* want = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
    if (!img || !want) {
        free(img);
        free(want);
        fail("No memory for the test.");
        return;
    }
    do {
        uint8_t p[5] = {ol::Pattern};
        ol::put32(p + 1, size);
        if (ask(p, sizeof(p), 3000) != ol::Ok) {
            fail("Link test: the C5 did not take it.");
            break;
        }
        if (baud != 0 && !linkAt(baud)) {
            fail("Link test: %lu baud did not hold.", static_cast<unsigned long>(baud));
            break;
        }
        const uint32_t at = linkota::baud();
        setStep("Link test", 0, size);
        const uint32_t dropped0 = linkota::droppedFrames();
        const uint32_t t0 = millis();
        PullStats st{};
        const bool took = pullInto(img, size, &st, true, true);
        const uint32_t ms = millis() - t0;
        const uint32_t dropped = linkota::droppedFrames() - dropped0;
        linkOwn();
        ol::testPattern(want, size);
        uint32_t wrong = 0;
        for (uint32_t i = 0; i < size; ++i) wrong += img[i] != want[i];
        MLOGI("update", "link test: %lu bursts, first piece after %lu ms, a burst %lu ms (averages)",
              static_cast<unsigned long>(st.asked), static_cast<unsigned long>(st.asked ? st.waitMs / st.asked : 0),
              static_cast<unsigned long>(st.asked ? st.flowMs / st.asked : 0));
        // Short: the status line holds 95 characters. Then the bursts: asked again, pieces failing the CRC-32,
        // pieces after a lost one, frames the link dropped; the average wait for a burst's first piece and
        // the average time from its first piece to its last, in ms.
        setMessage("Link %lu: %luKB %lus %luB/s %s; %lu bursts %lu/%lu/%lu/%lu wait %lu flow %lu",
                   static_cast<unsigned long>(at), static_cast<unsigned long>(kb),
                   static_cast<unsigned long>(ms / 1000),
                   static_cast<unsigned long>(ms ? static_cast<uint64_t>(size) * 1000 / ms : 0),
                   !took ? "STOPPED" : wrong ? "WRONG" : "ok", static_cast<unsigned long>(st.asked),
                   static_cast<unsigned long>(st.again), static_cast<unsigned long>(st.badCrc),
                   static_cast<unsigned long>(st.gaps), static_cast<unsigned long>(dropped),
                   static_cast<unsigned long>(st.asked ? st.waitMs / st.asked : 0),
                   static_cast<unsigned long>(st.asked ? st.flowMs / st.asked : 0));
        MLOGI("update", "%s (%lu bytes wrong)", status().message, static_cast<unsigned long>(wrong));
        setPhase(took && wrong == 0 ? Phase::Checked : Phase::Failed);
    } while (false);
    c5Leave();
    free(img);
    free(want);
}

struct JobArgs {
    Kind kind;
    Net net;
    uint32_t kb;
    uint32_t baud;
};
JobArgs g_job{};

void jobTask(void*) {
    const JobArgs j = g_job;
    keepawake::hold(&g_job);  // no stand-by in the middle
    if (j.kind == Kind::Install) {
        runInstall(j.net);
        markTrial();  // whatever happened: a C5 left on trial is kept or taken back, as the S3 runs
    } else if (j.kind == Kind::LinkTest)
        runLinkTest(j.kb, j.baud);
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

bool startJob(Kind kind, Net net, uint32_t kb = 0, uint32_t baud = 0) {
    if (g_busy) return false;
    g_busy = true;
    g_job = {kind, net, kb, baud};
    portENTER_CRITICAL(&g_mux);
    S->st.net = net;
    S->st.step[0] = '\0';
    S->st.done = S->st.total = 0;
    portEXIT_CRITICAL(&g_mux);
    // Internal RAM for the stack: the flash writes turn the PSRAM cache off.
    if (xTaskCreatePinnedToCore(jobTask, "update", 12288, nullptr, 1, nullptr, 0) != pdPASS) {
        g_busy = false;
        return false;
    }
    return true;
}

// ---- keeping the new apps ----
//
// Watched on the main loop from the start, and after an install job, until both boards run apps that are
// kept: the rules are in mantis_otatrial.h (and fwupdate.cpp). The C5's state comes with its Info, asked
// every two seconds; Keep and Revert are sent at most every two seconds, ten times.
struct Trial {
    bool armed = true;
    bool init = false;
    bool ownPending = false;
    uint32_t startMs = 0;
    uint32_t seen = 0;     // the Info last read
    uint32_t askedAt = 0;  // the last Hello
    uint32_t sentAt = 0;   // the last Keep or Revert
    int sends = 0;
};
Trial g_trial;

void markTrial() { g_trial = Trial{}; }

void keepOwn() {
    esp_ota_mark_app_valid_cancel_rollback();
    g_trial.ownPending = false;
    MLOGI("update", "the new app %s works with the C5: kept", MANTIS_VERSION_FULL);
}

void giveUpOwn(const char* why) {
    MLOGW("update", "the new app %s goes back to the previous one: %s", MANTIS_VERSION_FULL, why);
    PeerOta peer{};
    const bool peerPending = lastInfo(peer) && peer.pending;
    if (c5::linkUp() && peerPending) {
        const uint8_t op = ol::Revert;
        sendOp(&op, 1);
        delay(300);
    } else if (!c5::linkUp()) {
        c5::restart();  // a C5 on trial goes back at this start; one already kept just restarts
        delay(100);
    }
    // A restart with the new app still on trial: the bootloader gives it up and starts the previous one.
    // (esp_ota_mark_app_invalid_rollback_and_reboot refuses after the first update that followed a flash
    // from the PC - the OTA table then holds no entry for the previous app - while the bootloader falls
    // back to the first slot, where the PC wrote it.)
    hal::restart();
}

void trialStep() {
    Trial& t = g_trial;
    const uint32_t now = millis();
    if (!t.init) {
        t.init = true;
        t.ownPending = runningPending();
        t.startMs = now;
        t.seen = seqOf(S->mail.infoSeq);
    }
    PeerOta peer{};
    ot::View v{};
    v.hasPeer = c5::available();
    v.ownPending = t.ownPending;
    v.upMs = now;
    v.watchMs = now - t.startMs;
    if (v.hasPeer && seqOf(S->mail.infoSeq) != t.seen) {
        t.seen = seqOf(S->mail.infoSeq);
        v.fresh = lastInfo(peer);
        v.peerPending = peer.pending;
        v.sameVersion = ft::compareVersions(peer.version, MANTIS_VERSION_FULL) == 0;
    }
    const ot::Action act = ot::decide(v, kProveMs, kTrialMs);
    switch (act) {
        case ot::Action::KeepOwn:
            keepOwn();
            break;
        case ot::Action::GiveUpOwn:
            giveUpOwn(v.fresh ? "the C5 runs another version" : "it did not get to run with the C5");
            return;
        case ot::Action::KeepPeer:
        case ot::Action::RevertPeer:
            if (now - t.sentAt > 2000 && t.sends < 10) {
                const bool keep = act == ot::Action::KeepPeer;
                const uint8_t op = keep ? ol::Keep : ol::Revert;
                sendOp(&op, 1);
                t.sentAt = now;
                ++t.sends;
                MLOGI("update", "the C5's new app %s is on trial: %s", peer.version,
                      keep ? "keep it" : "the S3 runs another version, take it back");
            }
            break;
        case ot::Action::Done:
            t.armed = false;
            return;
        case ot::Action::Wait:
            break;
    }
    if (!v.hasPeer) return;
    if (c5::linkUp() && now - t.askedAt >= 2000) {
        t.askedAt = now;
        const uint8_t hello = ol::Hello;
        sendOp(&hello, 1);
    }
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
        out.printf("  network: %s\r\n", g_net == Net::Lan ? "cable (the C5's Ethernet)" : "Wi-Fi (the C5's)");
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
#if defined(MANTIS_OTA_TEST)
    if (strcmp(sub, "usessid") == 0 && argc > 2 && netscan::hasCreds()) {  // test builds only
        char pass[65];
        snprintf(pass, sizeof(pass), "%s", netscan::savedPass());
        netscan::saveCreds(argv[2], pass);
        memset(pass, 0, sizeof(pass));
        out.printf("  test: network %s, with the saved password\r\n", netscan::savedSsid());
        return;
    }
#endif
    if (strcmp(sub, "linktest") == 0) {
        const uint32_t kb = argc > 2 ? static_cast<uint32_t>(atoi(argv[2])) : 256;
        const uint32_t baud = argc > 3 ? static_cast<uint32_t>(strtoul(argv[3], nullptr, 10)) : 0;
        if (kb < 1 || kb > 4096 || !c5::available() || (baud != 0 && (baud < ol::kMinBaud || baud > ol::kMaxBaud))) {
            out.printf("  usage: update linktest [KB, 1-4096] [baud, %lu-%lu] (needs the C5)\r\n",
                       static_cast<unsigned long>(ol::kMinBaud), static_cast<unsigned long>(ol::kMaxBaud));
            return;
        }
        out.printf(startJob(Kind::LinkTest, g_net, kb, baud) ? "  started: 'update' shows how it goes\r\n"
                                                             : "  not started: a job is running\r\n");
        return;
    }
    if (sub[0] != '\0') {
        out.printf("  usage: update [check [wifi|lan] | install | net wifi|lan | auto on|off | slots | "
                   "linktest [KB] [baud]]\r\n");
        return;
    }
    const Status s = status();
    out.printf("  network    %s; check at start %s\r\n", g_net == Net::Lan ? "cable (C5)" : "Wi-Fi (C5)",
               g_atStart ? "on" : "off");
    out.printf("  state      %s%s%s\r\n", phaseText(s.phase), s.step[0] && busy() ? ": " : "",
               busy() ? s.step : "");
    if (busy() && s.total) out.printf("  progress   %lu / %lu\r\n", static_cast<unsigned long>(s.done),
                                      static_cast<unsigned long>(s.total));
    printBoard(out, "S3", s.s3);
    printBoard(out, "C5", s.c5);
    if (s.message[0]) out.printf("  %s\r\n", s.message);
    if (g_trial.armed)
        out.printf("  trial      the S3's app %s; watching the C5's\r\n", g_trial.ownPending ? "on trial" : "kept");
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
    commands.add({"update", "[check [wifi|lan] | install | net wifi|lan | auto on|off | slots | linktest [KB] [baud]]",
                  "the update over the air from smartilab.it, both boards (through the C5)", cmdUpdate, nullptr});
}

void openUpdatesPage() { ui::openScreenTitled("Updates"); }

// The watch of the new apps (above), then the check at start: once, a while after the start, if it is on
// and the chosen network can be had - and only while the menu is shown, so it does not take the C5's radio
// or its bus from a tool in use. It waits for the C5 on the link: after a power-off the C5 wakes a few
// seconds after the S3, and on a device still being built it is not there, so no check runs and no
// update is offered. When it finds a new version it asks, once, over the menu: Yes opens the Updates page,
// No does nothing.
void mainLoop() {
    if (S == nullptr) return;
    if (g_trial.armed && !g_busy) trialStep();
    static bool asked = false;
    if (!asked && !g_busy && ui::onMenu()) {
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
    if (g_startChecked || !g_atStart || millis() < kCheckAtStartMs || !ui::onMenu() || g_busy || g_trial.armed)
        return;
    if (!c5::available() || !c5::linkUp()) return;
    g_startChecked = true;
    if (g_net == Net::Wifi && !netscan::hasCreds()) return;
    startJob(Kind::CheckAtStart, g_net);
}

}  // namespace detail

}  // namespace mantis::fwupdate

#endif  // MANTIS_HAS_DISPLAY
