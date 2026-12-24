// Mantis - tool "update": the radio board's side (the C5). See fwupdate.h and mantis_otalink.h.
//
// The C5 answers the S3 over the link. It writes a new app into its free slot piece by piece as the S3
// sends it (Begin/Data/Finish), each piece acknowledged before the next comes; the pieces are written on
// the link's own loop. When the S3 updates over the cable, the C5 is also its way to the internet: it
// opens a TCP connection on its wired Ethernet and carries the bytes both ways (TcpOpen/TcpSend/TcpData).
// The TLS runs on the S3 - the C5 has no PSRAM and its RAM cannot hold the TLS buffers. The connection
// runs on a task of its own, so the link keeps answering meanwhile.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab

// Only on the boards without a display: the radio board. The S3 never plays this part.
#if !(defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY)

#include <Arduino.h>
#include <NetworkClient.h>
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstring>

#include "core/log.h"
#include "mantis_otalink.h"
#include "mantis_version.h"
#include "tools/ethernet/ethernet.h"
#include "tools/fwupdate/fwupdate_internal.h"
#include "tools/link/link.h"

namespace mantis::fwupdate::detail {

namespace ol = mantis::otalink;

namespace {

constexpr uint32_t kAckWaitMs = 1500;  // a TcpData piece is sent again if the S3 has not taken it by then
constexpr int kAckTries = 10;
constexpr uint32_t kConnectMs = 15000;

// One writer, used on the link's loop (Begin/Data/Finish).
Writer g_w;
uint32_t g_restartAt = 0;  // restart into the new app at this time (0 = no)

// The job task: NetUp, or a TCP connection. One at a time.
volatile bool g_job = false;
uint8_t g_jobOp = 0;
char g_host[64];
uint16_t g_port = 0;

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

void sendNet() {
    const ethernet::Link& l = ethernet::link();
    uint8_t p[7] = {ol::Net, static_cast<uint8_t>(l.linkUp ? 1 : 0), static_cast<uint8_t>(l.hasIp ? 1 : 0)};
    memcpy(p + 3, l.ip, 4);
    send(p, sizeof(p));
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

// The job is marked done before its last word goes out, so the S3 can start the next one at once.
void jobTask(void*) {
    if (g_jobOp == ol::NetUp) {
        netUp();
        g_job = false;
        sendNet();
    } else {
        const TcpOutcome o = runTcp();
        g_job = false;
        if (o.opened && o.closedByS3) sendStatus(ol::TcpClose, ol::Ok);
        else if (o.opened) sendTcpEnd(o.code, o.total);
    }
    vTaskDelete(nullptr);
}

void startJob(uint8_t op, const uint8_t* p, uint8_t len) {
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
    g_jobOp = op;
    g_job = true;
    if (xTaskCreate(jobTask, "update", 6144, nullptr, 1, nullptr) != pdPASS) {
        g_job = false;
        sendStatus(op, ol::Busy, 0, "no memory for the task");
    }
}

void onFrame(const uint8_t* p, uint8_t len) {
    const uint8_t op = p[0];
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
                g_restartAt = millis() + 600;  // after the Status is out
                if (g_restartAt == 0) g_restartAt = 1;
            }
            break;
        }
        case ol::Abort:
            writerAbort(g_w);
            g_w.ready = false;
            sendStatus(op, ol::Ok);
            break;
        case ol::NetUp:
        case ol::TcpOpen:
            startJob(op, p, len);
            break;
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

void radioBegin() { linkota::setHandler(onFrame); }

void radioLoop() {
    if (g_restartAt != 0 && static_cast<int32_t>(millis() - g_restartAt) >= 0) {
        MLOGI("update", "restarting into the new app");
        delay(50);
        ESP.restart();
    }
}

}  // namespace mantis::fwupdate::detail

#endif  // !MANTIS_HAS_DISPLAY
