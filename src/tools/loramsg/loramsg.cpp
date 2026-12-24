// Mantis - tool "loramsg": LoRa Messaging. See loramsg.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "loramsg.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <esp_random.h>
#include <mbedtls/gcm.h>
#include <mbedtls/sha256.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "core/psram.h"
#include "core/clock.h"
#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "mantis_loramsg.h"
#include "tools/link/link.h"

namespace mantis {

namespace messaging {

namespace {

namespace fr = ::mantis::loramsg;

// The same frequency presets as the other LoRa tools. 868.5 MHz by default: away from 869.525, where
// Meshtastic and many private networks sit.
constexpr uint32_t kFreqs[] = {868100000u, 868300000u, 868500000u, 869525000u, 915000000u, 433000000u};
constexpr int kFreqN = static_cast<int>(sizeof(kFreqs) / sizeof(kFreqs[0]));
constexpr uint8_t kBw125 = 0x04;
constexpr uint32_t kAckWaitMs = 3000;   // after our message went out: wait this long for acknowledgements
constexpr int kMaxTries = 2;            // send it at most twice
constexpr uint32_t kRestartMs = 2500;   // re-arm the receive when the C5 stops answering this long
constexpr uint32_t kTxAnswerMs = 8000;  // the C5 answers a send within this, or it is lost
constexpr char kPrefs[] = "loramsg";

Settings g_set;
uint32_t g_id = 0;
uint8_t g_key[16];
uint8_t g_chan = 0;
bool g_loaded = false;
bool g_running = false;
uint32_t g_lastStartMs = 0;

PsramArray<Message, kMaxMessages> g_msgs;  // in PSRAM (core/psram.h)
int g_n = 0, g_head = 0;  // ring: g_head is the next slot; the oldest is g_head - g_n
uint32_t g_changes = 0;
fr::Dedup g_dedup;

// What the C5 is sending for us right now (one at a time).
enum class Tx : uint8_t { Idle, Text, Ack };
Tx g_txKind = Tx::Idle;
uint32_t g_txSeqAt = 0;  // c5::loraTxSeq() when it was handed over: the answer moves it on
uint32_t g_txAt = 0;

// Our message in flight.
int g_outSlot = -1;  // its slot in g_msgs, -1 = none
uint32_t g_outNonce = 0;
uint8_t g_outFrame[fr::kMaxFrame];
size_t g_outLen = 0;
int g_outTries = 0;
bool g_outNeedTx = false;      // to (re)send when the radio is free
bool g_outWaiting = false;     // sent: waiting for acknowledgements until g_ackDeadline
uint32_t g_ackDeadline = 0;
uint32_t g_ackFrom[4];         // the units that acknowledged it (each counted once)
int g_ackN = 0;

// Acknowledgements we owe (sent after a short random delay, so two receivers do not collide).
struct PendingAck {
    uint32_t src = 0, nonce = 0, due = 0;
    bool used = false;
};
PendingAck g_acks[4];

int slotOf(int i) { return (g_head - g_n + i + kMaxMessages * 2) % kMaxMessages; }

int addMessage(const Message& m) {
    const int slot = g_head;
    if (slot == g_outSlot) g_outSlot = -1;  // overwriting our own in-flight message (30 later): let it go
    g_msgs[slot] = m;
    g_head = (g_head + 1) % kMaxMessages;
    if (g_n < kMaxMessages) ++g_n;
    ++g_changes;
    return slot;
}

void stampTime(char* out) {
    struct tm t;
    if (clock::local(t)) snprintf(out, 6, "%02d:%02d", t.tm_hour, t.tm_min);
    else out[0] = '\0';
}

// Append a line to /mantis/lora/chat-<date>.txt (best effort: nothing without a card).
void logLine(const char* who, const Message& m) {
    if (!sdcard::mount()) return;
    char dir[32];
    snprintf(dir, sizeof(dir), "%s/lora", files::kFolder);
    if (!SD.exists(files::kFolder)) SD.mkdir(files::kFolder);
    if (!SD.exists(dir)) SD.mkdir(dir);
    struct tm t;
    char path[64], when[24];
    if (clock::local(t)) {
        snprintf(path, sizeof(path), "%s/chat-%04d%02d%02d.txt", dir, t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
        snprintf(when, sizeof(when), "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
    } else {
        snprintf(path, sizeof(path), "%s/chat.txt", dir);
        snprintf(when, sizeof(when), "+%lus", static_cast<unsigned long>(millis() / 1000));
    }
    File f = SD.open(path, FILE_APPEND);
    if (!f) return;
    if (m.state == State::Received)
        f.printf("%s %s: %s  (%d dBm, SNR %d)\r\n", when, who, m.text, m.rssi, m.snr);
    else
        f.printf("%s %s: %s  [%s]\r\n", when, who, m.text, stateText(m.state));
    f.close();
}

void deriveKey() {
    char buf[80];
    snprintf(buf, sizeof(buf), "mantis-loramsg|%s|%s", g_set.channel, g_set.key);
    uint8_t h[32];
    mbedtls_sha256(reinterpret_cast<const unsigned char*>(buf), strlen(buf), h, 0);
    memcpy(g_key, h, sizeof(g_key));
    g_chan = fr::channelId(g_set.channel);
}

// Encrypt and authenticate one frame: header (in clear, authenticated) + body + tag. Returns its length.
size_t seal(uint8_t type, uint32_t nonce, const uint8_t* plain, size_t plen, uint8_t* out) {
    fr::Header h;
    h.type = type;
    h.chan = g_chan;
    h.src = g_id;
    h.nonce = nonce;
    fr::packHeader(h, out);
    uint8_t iv[12];
    fr::ivFor(h, iv);
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    int rc = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, g_key, 128);
    if (rc == 0)
        rc = mbedtls_gcm_crypt_and_tag(&ctx, MBEDTLS_GCM_ENCRYPT, plen, iv, sizeof(iv), out, fr::kHeaderLen, plain,
                                       out + fr::kHeaderLen, fr::kTagLen, out + fr::kHeaderLen + plen);
    mbedtls_gcm_free(&ctx);
    return rc == 0 ? fr::kHeaderLen + plen + fr::kTagLen : 0;
}

// Check and decrypt one frame of our channel. False for anything else (another network, another key,
// a corrupted or forged frame: the tag does not match).
bool unseal(const uint8_t* in, size_t len, fr::Header& h, uint8_t* plain, size_t& plen) {
    if (len > fr::kMaxFrame || !fr::parseHeader(in, len, h) || h.chan != g_chan) return false;
    plen = len - fr::kHeaderLen - fr::kTagLen;
    uint8_t iv[12];
    fr::ivFor(h, iv);
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    int rc = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, g_key, 128);
    if (rc == 0)
        rc = mbedtls_gcm_auth_decrypt(&ctx, plen, iv, sizeof(iv), in, fr::kHeaderLen, in + fr::kHeaderLen + plen,
                                      fr::kTagLen, in + fr::kHeaderLen, plain);
    mbedtls_gcm_free(&ctx);
    return rc == 0;
}

void loadSettings() {
    if (g_loaded) return;
    g_loaded = true;
    Preferences p;
    if (p.begin(kPrefs, false)) {  // read-write: creates the namespace on the first start (no NOT_FOUND log)
        g_id = p.getUInt("id", 0);
        p.getString("name", g_set.name, sizeof(g_set.name));
        p.getString("chan", g_set.channel, sizeof(g_set.channel));
        p.getString("key", g_set.key, sizeof(g_set.key));
        g_set.freqIdx = p.getUChar("freq", 2);
        p.end();
    }
    bool save = false;
    if (g_id == 0) {  // a random id, made once: not derived from the MAC, so it does not identify the board
        while (g_id == 0) g_id = esp_random();
        save = true;
    }
    if (g_set.name[0] == '\0') snprintf(g_set.name, sizeof(g_set.name), "Mantis-%04X", static_cast<unsigned>(g_id & 0xFFFF));
    if (g_set.channel[0] == '\0') strlcpy(g_set.channel, "mantis", sizeof(g_set.channel));
    if (g_set.freqIdx >= kFreqN) g_set.freqIdx = 2;
    if (save) {
        Preferences w;
        if (w.begin(kPrefs, false)) {
            w.putUInt("id", g_id);
            w.end();
        }
    }
    deriveKey();
}

void saveSettings() {
    Preferences p;
    if (!p.begin(kPrefs, false)) return;
    p.putString("name", g_set.name);
    p.putString("chan", g_set.channel);
    p.putString("key", g_set.key);
    p.putUChar("freq", g_set.freqIdx);
    p.end();
}

void startRx() {
    c5::loraStart(kFreqs[g_set.freqIdx], kSf, kBw125, kSync);
    g_lastStartMs = millis();
}

void queueAck(uint32_t src, uint32_t nonce) {
    for (const PendingAck& a : g_acks)
        if (a.used && a.src == src && a.nonce == nonce) return;
    for (PendingAck& a : g_acks)
        if (!a.used) {
            a.src = src;
            a.nonce = nonce;
            a.due = millis() + 150 + esp_random() % 450;
            a.used = true;
            return;
        }
}

void finishOut() {
    if (g_outSlot >= 0) logLine("me", g_msgs[g_outSlot]);
    g_outSlot = -1;
    g_outNeedTx = false;
    g_outWaiting = false;
    ++g_changes;
}

void handOver(Tx kind, const uint8_t* frame, size_t len) {
    g_txSeqAt = c5::loraTxSeq();  // before sending: the answer moves it on
    c5::loraTx(frame, static_cast<uint8_t>(len), kTxDbm);
    g_txKind = kind;
    g_txAt = millis();
}

// Every packet from the C5 while the receive runs.
void onPacket(const c5::LoraPktInfo& pk, const uint8_t* payload, uint8_t len) {
    if (!g_running || !pk.crcOk) return;
    fr::Header h;
    uint8_t plain[fr::kMaxFrame];
    size_t plen = 0;
    if (!unseal(payload, len, h, plain, plen) || h.src == g_id) return;
    if (h.type == fr::Text) {
        const bool dup = g_dedup.seen(h.src, h.nonce);
        queueAck(h.src, h.nonce);  // also for a repeat: the sender missed our first acknowledgement
        if (dup) return;
        Message m;
        if (!fr::parseText(plain, plen, m.name, sizeof(m.name), m.text, sizeof(m.text))) return;
        m.state = State::Received;
        m.rssi = pk.rssi;
        m.snr = pk.snr;
        stampTime(m.time);
        addMessage(m);
        logLine(m.name[0] ? m.name : "?", m);
    } else if (h.type == fr::Ack) {
        uint32_t s = 0, n = 0;
        if (!fr::parseAck(plain, plen, s, n) || s != g_id || g_outSlot < 0 || n != g_outNonce) return;
        for (int i = 0; i < g_ackN; ++i)
            if (g_ackFrom[i] == h.src) return;  // this unit already counted
        if (g_ackN < 4) g_ackFrom[g_ackN++] = h.src;
        Message& m = g_msgs[g_outSlot];
        if (m.acks == 0 || pk.rssi > m.rssi) {
            m.rssi = pk.rssi;
            m.snr = pk.snr;
        }
        ++m.acks;
        m.state = State::Delivered;
        ++g_changes;
    }
}

}  // namespace

int freqCount() { return kFreqN; }
uint32_t freqAt(int i) { return (i >= 0 && i < kFreqN) ? kFreqs[i] : kFreqs[2]; }

void start() {
    loadSettings();
    if (!c5::available()) return;
    c5::setLoraPacketSink(&onPacket);
    g_running = true;
    g_dedup.clear();
    startRx();
}

void stop() {
    if (!g_running) return;
    g_running = false;
    c5::setLoraPacketSink(nullptr);
    c5::loraStop();
    if (g_outSlot >= 0) {  // leaving with a message in flight: it ends here
        Message& m = g_msgs[g_outSlot];
        if (m.acks == 0) m.state = g_outTries > 0 ? State::NoReply : State::Failed;
        finishOut();
    }
    g_txKind = Tx::Idle;
    for (PendingAck& a : g_acks) a.used = false;
}

bool running() { return g_running; }

void poll() {
    if (!g_running) return;
    const uint32_t now = millis();
    // Re-arm the receive when the C5 stops answering (still starting, rebooted, or another radio took
    // the shared bus).
    if (now - g_lastStartMs > kRestartMs && (c5::loraStatusMs() == 0 || now - c5::loraStatusMs() > kRestartMs))
        startRx();

    // A send handed to the C5: wait for its answer.
    if (g_txKind != Tx::Idle) {
        if (c5::loraTxSeq() != g_txSeqAt) {
            const c5::LoraTxInfo& r = c5::loraTxInfo();
            if (g_txKind == Tx::Text && g_outSlot >= 0) {
                Message& m = g_msgs[g_outSlot];
                if (r.result == 0) {  // on the air: now the acknowledgements
                    if (m.state != State::Delivered) m.state = State::Waiting;
                    g_outWaiting = true;
                    g_ackDeadline = now + kAckWaitMs;
                } else if (r.result == 1) {  // the C5 was busy (an acknowledgement going out): try again
                    g_outNeedTx = true;
                    --g_outTries;
                } else if (r.result == 2) {
                    m.state = State::DutyCycle;
                    m.waitMs = r.waitMs;
                    finishOut();
                } else {
                    m.state = State::Failed;
                    finishOut();
                }
                ++g_changes;
            }
            g_txKind = Tx::Idle;
        } else if (now - g_txAt > kTxAnswerMs) {  // no answer: the frame or the C5 was lost
            if (g_txKind == Tx::Text && g_outSlot >= 0) {
                g_msgs[g_outSlot].state = State::Failed;
                finishOut();
            }
            g_txKind = Tx::Idle;
        }
        return;
    }

    // Acknowledgements we owe, when due (short, and someone is waiting for them).
    for (PendingAck& a : g_acks) {
        if (!a.used || static_cast<int32_t>(now - a.due) < 0) continue;
        uint8_t body[8], frame[fr::kHeaderLen + 8 + fr::kTagLen];
        fr::packAck(a.src, a.nonce, body);
        const size_t n = seal(fr::Ack, esp_random(), body, sizeof(body), frame);
        a.used = false;
        if (n) {
            handOver(Tx::Ack, frame, n);
            return;
        }
    }

    // Our message: send it, or wait for the acknowledgements and resend once.
    if (g_outSlot < 0) return;
    if (g_outNeedTx) {
        g_outNeedTx = false;
        g_outWaiting = false;
        ++g_outTries;
        g_msgs[g_outSlot].state = g_msgs[g_outSlot].acks ? State::Delivered : State::Sending;
        handOver(Tx::Text, g_outFrame, g_outLen);
        ++g_changes;
        return;
    }
    if (g_outWaiting && static_cast<int32_t>(now - g_ackDeadline) >= 0) {
        Message& m = g_msgs[g_outSlot];
        if (m.acks > 0) {
            m.state = State::Delivered;
            finishOut();
        } else if (g_outTries < kMaxTries) {
            g_outNeedTx = true;
            g_outWaiting = false;
        } else {
            m.state = State::NoReply;
            finishOut();
        }
    }
}

bool send(const char* text) {
    loadSettings();
    if (!g_running || g_outSlot >= 0 || text == nullptr) return false;
    uint8_t plain[1 + fr::kMaxName + fr::kMaxText];
    const size_t plen = fr::packText(g_set.name, text, plain, sizeof(plain));
    if (plen == 0) return false;
    g_outNonce = esp_random();
    g_outLen = seal(fr::Text, g_outNonce, plain, plen, g_outFrame);
    if (g_outLen == 0) return false;
    Message m;
    m.state = State::Sending;
    strlcpy(m.text, text, sizeof(m.text));
    stampTime(m.time);
    g_outSlot = addMessage(m);
    g_outTries = 0;
    g_ackN = 0;
    g_outWaiting = false;
    g_outNeedTx = true;  // poll() hands it over as soon as the radio is free
    return true;
}

bool sending() { return g_outSlot >= 0; }
int count() { return g_n; }
const Message& at(int i) {
    if (i < 0) i = 0;
    if (i >= g_n) i = g_n > 0 ? g_n - 1 : 0;
    return g_msgs[slotOf(i)];
}
uint32_t changes() { return g_changes; }

const Settings& settings() {
    loadSettings();
    return g_set;
}

void setName(const char* name) {
    loadSettings();
    if (name == nullptr || name[0] == '\0') return;
    strlcpy(g_set.name, name, sizeof(g_set.name));
    saveSettings();
}

void setChannel(const char* channel, const char* key) {
    loadSettings();
    if (channel == nullptr || channel[0] == '\0') return;
    strlcpy(g_set.channel, channel, sizeof(g_set.channel));
    strlcpy(g_set.key, key ? key : "", sizeof(g_set.key));
    saveSettings();
    deriveKey();
    g_dedup.clear();
    ++g_changes;
}

void setFreqIdx(int i) {
    loadSettings();
    if (i < 0 || i >= kFreqN) return;
    g_set.freqIdx = static_cast<uint8_t>(i);
    saveSettings();
    if (g_running) startRx();
    ++g_changes;
}

uint32_t nodeId() {
    loadSettings();
    return g_id;
}

uint32_t dutyUsedMs() { return c5::loraStatusMs() ? c5::loraStatus().dutyUsedMs : 0; }
uint32_t dutyBudgetMs() { return c5::loraStatusMs() ? c5::loraStatus().dutyBudgetMs : 0; }
bool radioUp() {
    return c5::loraStatusMs() != 0 && millis() - c5::loraStatusMs() < 3000 && c5::loraStatus().present &&
           c5::loraStatus().running;
}

size_t sealFrame(uint8_t type, uint32_t nonce, const uint8_t* plain, size_t plen, uint8_t* out) {
    loadSettings();
    return seal(type, nonce, plain, plen, out);
}

bool unsealFrame(const uint8_t* in, size_t len, ::mantis::loramsg::Header& h, uint8_t* plain, size_t& plen) {
    loadSettings();
    return unseal(in, len, h, plain, plen);
}

const char* stateText(State s) {
    switch (s) {
    case State::Received: return "received";
    case State::Sending: return "sending";
    case State::Waiting: return "sent, waiting";
    case State::Delivered: return "delivered";
    case State::NoReply: return "no reply";
    case State::DutyCycle: return "no airtime left";
    case State::Failed: return "not sent";
    }
    return "?";
}

}  // namespace messaging

// ---- console ----------------------------------------------------------------------------------

namespace {

void printMessages(Output& out, int last) {
    const int n = messaging::count();
    for (int i = n > last ? n - last : 0; i < n; ++i) {
        const messaging::Message& m = messaging::at(i);
        if (m.state == messaging::State::Received)
            out.printf("  %5s %s: %s  (%d dBm, SNR %d)\r\n", m.time, m.name, m.text, m.rssi, m.snr);
        else
            out.printf("  %5s me: %s  [%s, %u ack, %d dBm]\r\n", m.time, m.text, messaging::stateText(m.state),
                       m.acks, m.rssi);
    }
}

// Encrypt a frame and read it back; then check that a changed byte and a wrong key are refused.
void selfTest(Output& out) {
    namespace fr = ::mantis::loramsg;
    uint8_t body[1 + fr::kMaxName + fr::kMaxText];
    const size_t blen = fr::packText("test", "hello over the air", body, sizeof(body));
    uint8_t frame[fr::kMaxFrame], plain[fr::kMaxFrame];
    // Same key derivation as the tool, local copy so the test does not depend on its state.
    auto keyFor = [](const char* chan, const char* pass, uint8_t key[16]) {
        char buf[80];
        snprintf(buf, sizeof(buf), "mantis-loramsg|%s|%s", chan, pass);
        uint8_t h[32];
        mbedtls_sha256(reinterpret_cast<const unsigned char*>(buf), strlen(buf), h, 0);
        memcpy(key, h, 16);
    };
    auto crypt = [](const uint8_t key[16], bool enc, fr::Header& h, const uint8_t* in, size_t n, uint8_t* outb,
                    uint8_t* tag) {
        uint8_t hdr[fr::kHeaderLen], iv[12];
        fr::packHeader(h, hdr);
        fr::ivFor(h, iv);
        mbedtls_gcm_context ctx;
        mbedtls_gcm_init(&ctx);
        int rc = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 128);
        if (rc == 0)
            rc = enc ? mbedtls_gcm_crypt_and_tag(&ctx, MBEDTLS_GCM_ENCRYPT, n, iv, 12, hdr, sizeof(hdr), in, outb,
                                                 fr::kTagLen, tag)
                     : mbedtls_gcm_auth_decrypt(&ctx, n, iv, 12, hdr, sizeof(hdr), tag, fr::kTagLen, in, outb);
        mbedtls_gcm_free(&ctx);
        return rc == 0;
    };
    uint8_t k1[16], k2[16];
    keyFor("mantis", "", k1);
    keyFor("mantis", "other", k2);
    fr::Header h;
    h.type = fr::Text;
    h.chan = fr::channelId("mantis");
    h.src = 0x12345678u;
    h.nonce = esp_random();
    uint8_t tag[fr::kTagLen];
    const bool enc = crypt(k1, true, h, body, blen, frame, tag);
    const bool dec = crypt(k1, false, h, frame, blen, plain, tag) && memcmp(plain, body, blen) == 0;
    frame[3] ^= 0x01;
    const bool tamper = !crypt(k1, false, h, frame, blen, plain, tag);
    frame[3] ^= 0x01;
    const bool wrongKey = !crypt(k2, false, h, frame, blen, plain, tag);
    out.printf("  encrypt %s, decrypt %s, changed byte refused %s, wrong key refused %s -> %s\r\n",
               enc ? "ok" : "FAIL", dec ? "ok" : "FAIL", tamper ? "yes" : "NO", wrongKey ? "yes" : "NO",
               (enc && dec && tamper && wrongKey) ? "PASS" : "FAIL");
}

void cmdMsg(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc >= 2 ? argv[1] : "";
    if (equalsIgnoreCase(sub, "start")) {
        messaging::start();
        out.println("  receiving on the channel");
        return;
    }
    if (equalsIgnoreCase(sub, "stop")) {
        messaging::stop();
        out.println("  stopped");
        return;
    }
    if (equalsIgnoreCase(sub, "send") && argc >= 3) {
        char text[151];
        size_t k = 0;
        for (int i = 2; i < argc && k < sizeof(text) - 1; ++i) {
            if (i > 2 && k < sizeof(text) - 1) text[k++] = ' ';
            for (const char* c = argv[i]; *c && k < sizeof(text) - 1; ++c) text[k++] = *c;
        }
        text[k] = '\0';
        if (!messaging::running()) messaging::start();
        out.println(messaging::send(text) ? "  queued" : "  not sent (empty, too long, or one still in flight)");
        return;
    }
    if (equalsIgnoreCase(sub, "name") && argc >= 3) {
        messaging::setName(argv[2]);
        out.printf("  name: %s\r\n", messaging::settings().name);
        return;
    }
    if (equalsIgnoreCase(sub, "chan") && argc >= 3) {
        messaging::setChannel(argv[2], argc >= 4 ? argv[3] : "");
        out.printf("  channel: %s, key %s\r\n", messaging::settings().channel,
                   messaging::settings().key[0] ? "set" : "none");
        return;
    }
    if (equalsIgnoreCase(sub, "freq") && argc >= 3) {
        const uint32_t hz = static_cast<uint32_t>(strtod(argv[2], nullptr) * 1000000.0);
        for (int i = 0; i < messaging::freqCount(); ++i)
            if (messaging::freqAt(i) == hz) {
                messaging::setFreqIdx(i);
                out.printf("  frequency %.3f MHz\r\n", hz / 1000000.0);
                return;
            }
        out.println("  one of: 868.1 868.3 868.5 869.525 915 433");
        return;
    }
    if (equalsIgnoreCase(sub, "selftest")) {
        selfTest(out);
        return;
    }
    const messaging::Settings& s = messaging::settings();
    out.printf("  %s, channel \"%s\" (key %s), %.3f MHz SF%u BW125 sync 0x%02X, %d dBm\r\n", s.name, s.channel,
               s.key[0] ? "set" : "none", messaging::freqAt(s.freqIdx) / 1000000.0, messaging::kSf,
               messaging::kSync, messaging::kTxDbm);
    out.printf("  id %08lX, %s; airtime %lu of %lu ms used in the last hour\r\n",
               static_cast<unsigned long>(messaging::nodeId()), messaging::running() ? "receiving" : "stopped",
               static_cast<unsigned long>(messaging::dutyUsedMs()), static_cast<unsigned long>(messaging::dutyBudgetMs()));
    printMessages(out, 10);
    out.println("  msg start | stop | send <text> | name <n> | chan <name> [key] | freq <MHz> | selftest");
}

class LoraMsgTool : public Tool {
public:
    const char* id() const override { return "loramsg"; }
    const char* title() const override { return "LoRa Messaging"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    void begin(CommandTable& commands) override {
        messaging::g_msgs.data();  // the table in PSRAM, before any other task can touch it
        if (!c5::available()) return;  // the screen and the protocol live on the board that drives the C5
        commands.add({"msg", "[start | stop | send <text> | name <n> | chan <name> [key] | freq <MHz> | selftest]",
                      "LoRa Messaging: text on a private, encrypted channel between Mantis units", cmdMsg, this});
    }
    void loop() override { messaging::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::LoraMsgTool;
MANTIS_TOOL(LoraMsgTool)
