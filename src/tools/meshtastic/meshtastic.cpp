// Mantis - tool "meshtastic": a Meshtastic node that reads the mesh and takes part in it. See meshtastic.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
// Only on the board with the display: it drives the C5's radio over the link and keeps the tables here.
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "meshtastic.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/aes.h>
#include <mbedtls/ccm.h>
#include <mbedtls/ecp.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "core/psram.h"
#include "core/clock.h"
#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_geo.h"
#include "mantis_loramsg.h"
#include "mantis_meshtastic.h"
#include "tools/gps/gps.h"
#include "tools/gps/zones.h"
#include "tools/link/link.h"

namespace mantis {

namespace meshtool {

namespace {

namespace ms = ::mantis::mesh;

constexpr uint32_t kRestartMs = 2500;
constexpr char kPrefs[] = "meshtastic";
constexpr uint32_t kFirstAnnounceMs = 4000;            // after the radio is up
constexpr uint32_t kAnnounceMs = 3UL * 3600UL * 1000UL;  // node info every three hours, as the firmware
constexpr uint32_t kPositionMs = 15UL * 60UL * 1000UL;   // a shared position every 15 minutes
constexpr uint32_t kRetryMs = 20000;                   // a direct message without ack goes again after this
constexpr int kTries = 3;
constexpr uint32_t kKeyWaitMs = 60000;                 // a direct message waits this long for the key
constexpr uint32_t kReplyGapMs = 120000;               // node-info answers to one node at most this often
constexpr int kQueue = 8;
constexpr size_t kMaxText = 200;
constexpr size_t kMaxFrame = 253;                      // what one link frame carries
constexpr uint32_t kNumReserved = 4;                   // node numbers below this are reserved

bool g_running = false;
bool g_loaded = false;
int g_preset = 0;
uint32_t g_lastStartMs = 0;
uint32_t g_changes = 0;

// this node
uint32_t g_myNum = 0;
char g_long[40] = "";
char g_short[5] = "";
uint8_t g_priv[32] = {};
uint8_t g_pub[32] = {};
bool g_keys = false;
uint8_t g_posBits = 0;
int g_dbm = 20;

Channel g_ch[kMaxChannels];
char g_chSpec[kMaxChannels][64];
int g_chN = 0;

uint32_t g_packets = 0, g_readable = 0, g_private = 0;
PsramArray<Node, kMaxNodes> g_nodes;  // in PSRAM (core/psram.h)
int g_nodeN = 0;
int g_order[kMaxNodes];  // indexes into g_nodes, most recently heard first
bool g_orderDirty = true;
PsramArray<ChatLine, kMaxChat> g_chat;  // in PSRAM (core/psram.h)
int g_chatN = 0, g_chatHead = 0;
uint32_t g_chatSeq = 0;
ChannelSeen g_seen[kMaxSeen];
int g_seenN = 0;
::mantis::loramsg::Dedup g_dedup;  // (sender, packet id): a packet relayed by several nodes counts once

// What goes out: a frame ready to send, or a direct message waiting for the receiver's key.
struct Out {
    bool live = false;
    uint8_t frame[kMaxFrame];
    uint8_t len = 0;
    uint32_t id = 0;
    uint32_t dest = 0;
    bool needAck = false;   // a direct message: retried until acked
    bool waitKey = false;   // not built yet: the receiver's key is not known
    uint8_t data[224];      // the Data message, kept while waiting for the key
    uint8_t dataLen = 0;
    uint8_t tries = 0;      // times on the air
    uint8_t refusals = 0;   // times the radio said no (busy, not receiving)
    uint32_t dueMs = 0;     // when to send (or, waiting for the key, when to give up)
};
PsramArray<Out, kQueue> g_q;  // in PSRAM (core/psram.h)
bool g_inFlight = false;
int g_inFlightIdx = -1;
uint32_t g_txSeqAt = 0;
uint32_t g_inFlightMs = 0;

uint32_t g_announceAt = 0;   // 0 = not scheduled
uint32_t g_positionAt = 0;

struct Acked {               // acks we sent, to repeat when the same message arrives again
    uint32_t from = 0, id = 0;
    uint8_t frame[96];
    uint8_t len = 0;
    uint32_t ms = 0;
};
Acked g_acked[6];
int g_ackedHead = 0;

struct Replied {             // node-info answers, at most one per node every kReplyGapMs
    uint32_t node = 0, ms = 0;
};
Replied g_replied[8];
int g_repliedHead = 0;

// The keys of the nodes we learned, kept on the device so direct messages work after a restart too.
struct KeyEntry {
    uint32_t num = 0;
    uint8_t key[32] = {};
    char name[24] = "";  // its long name, to show it before it is heard again
};
constexpr int kKeys = 16;
KeyEntry g_keyCache[kKeys];
int g_keyN = 0;

const uint8_t* cachedKey(uint32_t num) {
    for (int i = 0; i < g_keyN; ++i)
        if (g_keyCache[i].num == num) return g_keyCache[i].key;
    return nullptr;
}

const char* cachedName(uint32_t num) {
    for (int i = 0; i < g_keyN; ++i)
        if (g_keyCache[i].num == num && g_keyCache[i].name[0]) return g_keyCache[i].name;
    return nullptr;
}

void rememberKey(uint32_t num, const uint8_t key[32], const char* name) {
    int slot = -1;
    for (int i = 0; i < g_keyN; ++i)
        if (g_keyCache[i].num == num) slot = i;
    if (slot >= 0 && memcmp(g_keyCache[slot].key, key, 32) == 0 && strncmp(g_keyCache[slot].name, name, 23) == 0)
        return;  // known already
    if (slot < 0) {
        if (g_keyN == kKeys) {  // full: the oldest learned goes
            memmove(g_keyCache, g_keyCache + 1, sizeof(KeyEntry) * (kKeys - 1));
            --g_keyN;
        }
        slot = g_keyN++;
        g_keyCache[slot].num = num;
    }
    memcpy(g_keyCache[slot].key, key, 32);
    strlcpy(g_keyCache[slot].name, name, sizeof(g_keyCache[slot].name));
    Preferences p;
    if (p.begin("meshtastic", false)) {
        p.putBytes("keys", g_keyCache, sizeof(KeyEntry) * g_keyN);
        p.end();
    }
}

struct LogEntry {            // the latest packets heard (console `mesh log`)
    uint32_t ms = 0, from = 0, dest = 0, id = 0;
    uint8_t channel = 0, len = 0, hops = 0;
    int8_t rssi = 0;
    char what[28] = "";
};
LogEntry g_log[12];
int g_logHead = 0, g_logN = 0;
LogEntry* g_cur = nullptr;   // the entry of the packet being handled

void logWhat(const char* what) {
    if (g_cur) strlcpy(g_cur->what, what, sizeof(g_cur->what));
}

// ---- crypto ----

void sha256(const uint8_t* in, size_t len, uint8_t out[32]) { mbedtls_sha256(in, len, out, 0); }

int rng(void*, unsigned char* out, size_t n) {
    esp_fill_random(out, n);
    return 0;
}

// X25519: scalar x point (the base point when point is null). False for a weak (all-zero) result.
bool x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t* point) {
    mbedtls_ecp_group grp;
    mbedtls_mpi d;
    mbedtls_ecp_point P, R;
    mbedtls_ecp_group_init(&grp);
    mbedtls_mpi_init(&d);
    mbedtls_ecp_point_init(&P);
    mbedtls_ecp_point_init(&R);
    uint8_t k[32];
    memcpy(k, scalar, 32);
    k[0] &= 248;
    k[31] &= 127;
    k[31] |= 64;
    bool ok = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_CURVE25519) == 0 &&
              mbedtls_mpi_read_binary_le(&d, k, 32) == 0;
    if (ok) ok = point ? mbedtls_ecp_point_read_binary(&grp, &P, point, 32) == 0 : mbedtls_ecp_copy(&P, &grp.G) == 0;
    if (ok) ok = mbedtls_ecp_mul(&grp, &R, &d, &P, rng, nullptr) == 0;
    size_t olen = 0;
    if (ok) ok = mbedtls_ecp_point_write_binary(&grp, &R, MBEDTLS_ECP_PF_UNCOMPRESSED, &olen, out, 32) == 0 && olen == 32;
    mbedtls_ecp_point_free(&R);
    mbedtls_ecp_point_free(&P);
    mbedtls_mpi_free(&d);
    mbedtls_ecp_group_free(&grp);
    memset(k, 0, sizeof(k));
    if (!ok) return false;
    uint8_t acc = 0;
    for (int i = 0; i < 32; ++i) acc |= out[i];
    return acc != 0;
}

// The key of a pair of nodes: SHA-256 of their X25519 shared secret (a small cache: X25519 is slow).
struct PairCache {
    uint8_t peer[32];
    uint8_t key[32];
    bool used = false;
};
PairCache g_pairs[4];
int g_pairNext = 0;

bool pairKey(const uint8_t peer[32], uint8_t key[32]) {
    if (!g_keys) return false;
    for (const PairCache& c : g_pairs)
        if (c.used && memcmp(c.peer, peer, 32) == 0) {
            memcpy(key, c.key, 32);
            return true;
        }
    uint8_t shared[32];
    if (!x25519(shared, g_priv, peer)) return false;
    sha256(shared, 32, key);
    memset(shared, 0, sizeof(shared));
    PairCache& c = g_pairs[g_pairNext];
    g_pairNext = (g_pairNext + 1) % 4;
    memcpy(c.peer, peer, 32);
    memcpy(c.key, key, 32);
    c.used = true;
    return true;
}

// AES-CTR under a channel key (128 or 256 bits), the nonce from the packet id and the sender: the same
// operation encrypts and decrypts.
void channelCrypt(const Channel& c, uint32_t from, uint32_t id, const uint8_t* in, size_t len, uint8_t* out) {
    if (c.keyLen == 0) {
        memcpy(out, in, len);
        return;
    }
    uint8_t nonce[16], stream[16];
    ms::nonceFor(id, from, nonce);
    size_t off = 0;
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    mbedtls_aes_setkey_enc(&ctx, c.key, c.keyLen * 8);
    mbedtls_aes_crypt_ctr(&ctx, len, &off, nonce, stream, in, out);
    mbedtls_aes_free(&ctx);
}

// AES-256-CCM of a direct message: ciphertext, then the 8-byte tag and the 4-byte extra nonce.
size_t pkiEncrypt(const uint8_t key[32], uint32_t id, const uint8_t* in, size_t len, uint8_t* out) {
    uint32_t extra = esp_random();
    uint8_t nonce[13];
    ms::ccmNonce(id, g_myNum, extra, nonce);
    mbedtls_ccm_context ctx;
    mbedtls_ccm_init(&ctx);
    int rc = mbedtls_ccm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256);
    if (rc == 0) rc = mbedtls_ccm_encrypt_and_tag(&ctx, len, nonce, 13, nullptr, 0, in, out, out + len, 8);
    mbedtls_ccm_free(&ctx);
    if (rc != 0) return 0;
    memcpy(out + len + 8, &extra, 4);
    return len + ms::kPkiOverhead;
}

bool pkiDecrypt(const uint8_t key[32], uint32_t from, uint32_t id, const uint8_t* in, size_t len, uint8_t* out) {
    if (len <= ms::kPkiOverhead) return false;
    const size_t n = len - ms::kPkiOverhead;
    uint32_t extra;
    memcpy(&extra, in + n + 8, 4);
    uint8_t nonce[13];
    ms::ccmNonce(id, from, extra, nonce);
    mbedtls_ccm_context ctx;
    mbedtls_ccm_init(&ctx);
    int rc = mbedtls_ccm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256);
    if (rc == 0) rc = mbedtls_ccm_auth_decrypt(&ctx, n, nonce, 13, nullptr, 0, in, out, in + n, 8);
    mbedtls_ccm_free(&ctx);
    return rc == 0;
}

// ---- settings ----

void defaultNames() {
    snprintf(g_long, sizeof(g_long), "Mantis %04lx", static_cast<unsigned long>(g_myNum & 0xFFFF));
    snprintf(g_short, sizeof(g_short), "%04lx", static_cast<unsigned long>(g_myNum & 0xFFFF));
}

bool makeChannel(const char* spec, Channel& c) {
    c = Channel{};
    while (*spec == ' ') ++spec;
    const char* sp = strchr(spec, ' ');
    const size_t nameLen = sp ? static_cast<size_t>(sp - spec) : strlen(spec);
    if (nameLen == 0 || nameLen >= sizeof(c.name)) return false;
    memcpy(c.name, spec, nameLen);
    c.name[nameLen] = '\0';
    uint8_t psk[32];
    size_t pskLen = 1;
    psk[0] = 1;  // no key given: the default one
    if (sp) {
        while (*sp == ' ') ++sp;
        if (*sp) {
            pskLen = ms::decodePsk(sp, psk);
            if (pskLen == 0) return false;
        }
    }
    c.keyLen = static_cast<uint8_t>(ms::expandPsk(psk, pskLen, c.key));
    c.hash = ms::channelHash(c.name, c.key, c.keyLen);
    return true;
}

void computePrimary() {
    Channel& c = g_ch[0];
    const uint32_t messages = c.messages;
    c = Channel{};
    c.messages = messages;
    const uint8_t one = 1;
    c.keyLen = static_cast<uint8_t>(ms::expandPsk(&one, 1, c.key));
    c.hash = ms::channelHash(ms::preset(g_preset).name, c.key, c.keyLen);
    if (g_chN < 1) g_chN = 1;
}

void saveChannels() {
    Preferences p;
    if (!p.begin(kPrefs, false)) return;
    for (int i = 1; i < kMaxChannels; ++i) {
        char k[4] = {'c', 'h', static_cast<char>('0' + i), '\0'};
        if (i < g_chN) p.putString(k, g_chSpec[i]);
        else if (p.isKey(k)) p.remove(k);
    }
    p.end();
}

void loadSettings() {
    if (g_loaded) return;
    g_loaded = true;
    Preferences p;
    if (p.begin(kPrefs, false)) {
        g_preset = p.getUChar("preset", 0);
        g_myNum = p.getULong("num", 0);
        if (g_myNum < kNumReserved || g_myNum == ms::kBroadcast) {
            do {
                g_myNum = esp_random();
            } while (g_myNum < kNumReserved || g_myNum == ms::kBroadcast);
            p.putULong("num", g_myNum);
        }
        defaultNames();
        if (p.isKey("long")) p.getString("long", g_long, sizeof(g_long));
        if (p.isKey("short")) p.getString("short", g_short, sizeof(g_short));
        g_posBits = p.getUChar("pos", 0);
        g_dbm = p.getChar("dbm", 20);
        if (!p.isKey("priv") || p.getBytes("priv", g_priv, 32) != 32) {
            esp_fill_random(g_priv, 32);
            g_priv[0] &= 248;
            g_priv[31] = static_cast<uint8_t>((g_priv[31] & 127) | 64);
            p.putBytes("priv", g_priv, 32);
        }
        g_keys = x25519(g_pub, g_priv, nullptr);
        if (p.isKey("keys") && p.getBytesLength("keys") % sizeof(KeyEntry) == 0) {
            const size_t n = p.getBytesLength("keys") / sizeof(KeyEntry);
            g_keyN = static_cast<int>(n > kKeys ? kKeys : n);
            p.getBytes("keys", g_keyCache, sizeof(KeyEntry) * g_keyN);
        }
        g_chN = 1;
        for (int i = 1; i < kMaxChannels; ++i) {
            char k[4] = {'c', 'h', static_cast<char>('0' + i), '\0'};
            if (!p.isKey(k)) continue;
            char spec[64];
            p.getString(k, spec, sizeof(spec));
            if (makeChannel(spec, g_ch[g_chN])) {
                strlcpy(g_chSpec[g_chN], spec, sizeof(g_chSpec[0]));
                ++g_chN;
            }
        }
        p.end();
    }
    if (g_preset < 0 || g_preset >= ms::presetCount()) g_preset = 0;
    if (g_dbm < 2 || g_dbm > 22) g_dbm = 20;
    computePrimary();
}

uint8_t bwCode(uint32_t bwHz) {
    if (bwHz >= 500000u) return 0x06;
    if (bwHz >= 250000u) return 0x05;
    if (bwHz >= 125000u) return 0x04;
    return 0x03;
}

void startRx() {
    const ms::Preset& p = ms::preset(g_preset);
    const uint32_t hz = ms::frequencyHz(p.name, p.bwHz);
    if (hz) c5::loraStart(hz, p.sf, bwCode(p.bwHz), ms::kSync, ms::kPreamble);
    g_lastStartMs = millis();
    g_inFlight = false;
}

// ---- nodes, chat ----

Node& nodeFor(uint32_t num) {
    for (int i = 0; i < g_nodeN; ++i)
        if (g_nodes[i].num == num) return g_nodes[i];
    int slot = g_nodeN;
    if (g_nodeN < kMaxNodes) {
        ++g_nodeN;
    } else {  // full: reuse the one heard longest ago
        slot = 0;
        for (int i = 1; i < g_nodeN; ++i)
            if (g_nodes[i].lastMs < g_nodes[slot].lastMs) slot = i;
    }
    g_nodes[slot] = Node{};
    g_nodes[slot].num = num;
    const uint8_t* k = cachedKey(num);
    if (k) {
        memcpy(g_nodes[slot].publicKey, k, 32);
        g_nodes[slot].hasKey = true;
    }
    g_orderDirty = true;
    return g_nodes[slot];
}

void sortNodes() {
    if (!g_orderDirty) return;
    for (int i = 0; i < g_nodeN; ++i) g_order[i] = i;
    for (int i = 1; i < g_nodeN; ++i) {  // insertion sort by last heard, newest first (40 at most)
        const int v = g_order[i];
        int j = i - 1;
        while (j >= 0 && g_nodes[g_order[j]].lastMs < g_nodes[v].lastMs) {
            g_order[j + 1] = g_order[j];
            --j;
        }
        g_order[j + 1] = v;
    }
    g_orderDirty = false;
}

void countSeen(uint8_t hash) {
    for (int i = 0; i < g_seenN; ++i)
        if (g_seen[i].hash == hash) {
            ++g_seen[i].packets;
            g_seen[i].lastMs = millis();
            return;
        }
    if (g_seenN < kMaxSeen) {
        g_seen[g_seenN].hash = hash;
        g_seen[g_seenN].packets = 1;
        g_seen[g_seenN].lastMs = millis();
        ++g_seenN;
    }
}

ChatLine& addLine() {
    ChatLine& c = g_chat[g_chatHead];
    c = ChatLine{};
    c.seq = ++g_chatSeq;
    struct tm t;
    if (clock::local(t)) snprintf(c.time, sizeof(c.time), "%02d:%02d", t.tm_hour, t.tm_min);
    g_chatHead = (g_chatHead + 1) % kMaxChat;
    if (g_chatN < kMaxChat) ++g_chatN;
    ++g_changes;
    return c;
}

void copyText(char* dst, size_t cap, const uint8_t* text, size_t n) {
    const size_t k = n < cap - 1 ? n : cap - 1;
    memcpy(dst, text, k);
    dst[k] = '\0';
    for (size_t i = 0; i < k; ++i)
        if (static_cast<uint8_t>(dst[i]) < 0x20) dst[i] = ' ';
}

ChatLine* lineById(uint32_t id) {
    for (int i = 0; i < g_chatN; ++i) {
        ChatLine& c = g_chat[(g_chatHead - 1 - i + kMaxChat * 2) % kMaxChat];
        if (c.mine && c.id == id) return &c;
    }
    return nullptr;
}

void setState(uint32_t id, Sent s) {
    ChatLine* c = lineById(id);
    if (c && c->state != s) {
        c->state = s;
        ++g_changes;
    }
}

// ---- sending ----

uint32_t newId() {
    uint32_t id;
    do {
        id = esp_random();
    } while (id == 0);
    return id;
}

// Header + the Data message, encrypted with channel `chan`, or for `destKey` with the pair's key.
size_t buildFrame(uint32_t dest, uint32_t id, bool wantAck, uint8_t hopLimit, int chan, const uint8_t* destKey,
                  const uint8_t* data, size_t dlen, uint8_t* out) {
    ms::Header h;
    h.dest = dest;
    h.from = g_myNum;
    h.id = id;
    h.flags = ms::makeFlags(hopLimit, wantAck, hopLimit);
    h.nextHop = 0;
    h.relayNode = static_cast<uint8_t>(g_myNum & 0xFF);
    size_t n;
    if (destKey) {
        uint8_t key[32];
        if (!pairKey(destKey, key)) return 0;
        if (ms::kHeaderLen + dlen + ms::kPkiOverhead > kMaxFrame) return 0;
        h.channel = 0;
        n = pkiEncrypt(key, id, data, dlen, out + ms::kHeaderLen);
        memset(key, 0, sizeof(key));
        if (n == 0) return 0;
    } else {
        if (chan < 0 || chan >= g_chN || ms::kHeaderLen + dlen > kMaxFrame) return 0;
        h.channel = g_ch[chan].hash;
        channelCrypt(g_ch[chan], g_myNum, id, data, dlen, out + ms::kHeaderLen);
        n = dlen;
    }
    ms::writeHeader(h, out);
    return ms::kHeaderLen + n;
}

Out* freeSlot() {
    for (Out& o : g_q)
        if (!o.live) return &o;
    return nullptr;
}

bool enqueue(const uint8_t* frame, size_t len, uint32_t id, uint32_t dest, bool needAck) {
    Out* o = freeSlot();
    if (o == nullptr || len == 0 || len > kMaxFrame) return false;
    *o = Out{};
    memcpy(o->frame, frame, len);
    o->len = static_cast<uint8_t>(len);
    o->id = id;
    o->dest = dest;
    o->needAck = needAck;
    o->dueMs = millis();
    o->live = true;
    return true;
}

size_t encodeDataFor(uint32_t port, const uint8_t* payload, size_t plen, bool wantResponse, uint32_t requestId,
                     uint8_t* out, size_t cap) {
    ms::DataOut d;
    d.portnum = port;
    d.payload = payload;
    d.payloadLen = plen;
    d.wantResponse = wantResponse;
    d.requestId = requestId;
    return ms::encodeData(d, out, cap);
}

// Our node info: to everybody, or to one node (asking for its own when wantResponse).
void sendNodeInfo(uint32_t dest, bool wantResponse) {
    uint8_t user[128], data[160], frame[kMaxFrame];
    const size_t un = ms::encodeUser(g_myNum, g_long, g_short, ms::kHwPrivate, ms::kRoleClientMute,
                                     g_keys ? g_pub : nullptr, user, sizeof(user));
    const size_t dn = encodeDataFor(ms::kPortNodeInfo, user, un, wantResponse, 0, data, sizeof(data));
    const uint32_t id = newId();
    const size_t fn = buildFrame(dest, id, false, ms::kDefaultHopLimit, 0, nullptr, data, dn, frame);
    if (fn) enqueue(frame, fn, id, dest, false);
}

bool repliedRecently(uint32_t node) {
    const uint32_t now = millis();
    for (const Replied& r : g_replied)
        if (r.node == node && r.ms != 0 && now - r.ms < kReplyGapMs) return true;
    g_replied[g_repliedHead] = {node, now};
    g_repliedHead = (g_repliedHead + 1) % 8;
    return false;
}

// The ack (or a nak) of a message `id` from `to`: a Routing message on channel `chan`, with the ack proof
// when we hold the sender's key.
void sendRouting(uint32_t to, uint32_t requestId, uint32_t error, int chan, uint8_t hopLimit) {
    uint8_t routing[24], data[48], frame[96];
    size_t rn = ms::encodeRouting(error, nullptr, 0, routing, sizeof(routing));
    const Node* n = findNode(to);
    if (error == ms::kRoutingNone && n && n->hasKey && g_keys) {
        uint8_t key[32], in[64], mac[32];
        const size_t inLen = ms::ackProofInput(g_myNum, to, requestId, routing, rn, in, sizeof(in));
        if (inLen && pairKey(n->publicKey, key)) {
            mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, 32, in, inLen, mac);
            rn = ms::encodeRouting(error, mac, ms::kAckProofLen, routing, sizeof(routing));
        }
        memset(key, 0, sizeof(key));
    }
    const size_t dn = encodeDataFor(ms::kPortRouting, routing, rn, false, requestId, data, sizeof(data));
    const uint32_t id = newId();
    const size_t fn = buildFrame(to, id, false, hopLimit, chan, nullptr, data, dn, frame);
    if (fn == 0) return;
    enqueue(frame, fn, id, to, false);
    if (error == ms::kRoutingNone) {  // kept to repeat if the same message comes again
        Acked& a = g_acked[g_ackedHead];
        a.from = to;
        a.id = requestId;
        a.len = static_cast<uint8_t>(fn < sizeof(a.frame) ? fn : 0);
        if (a.len) memcpy(a.frame, frame, a.len);
        a.ms = millis();
        g_ackedHead = (g_ackedHead + 1) % 6;
    }
}

void resendAck(uint32_t from, uint32_t id) {
    for (Acked& a : g_acked)
        if (a.from == from && a.id == id && a.len && millis() - a.ms > 3000) {
            a.ms = millis();
            enqueue(a.frame, a.len, newId(), from, false);  // the same ack bytes; its queue id is ours only
            return;
        }
}

void sendPosition() {
    const nmea::Fix& f = gps::fix();
    if (!(gps::begun() && gps::receiving() && f.valid)) return;
    if (zones::inside(f.lat, f.lon) >= 0) return;  // never from inside an exclusion zone
    int32_t lat = static_cast<int32_t>(f.lat * 1e7), lon = static_cast<int32_t>(f.lon * 1e7);
    lat = ms::reducePrecision(lat, g_posBits);
    lon = ms::reducePrecision(lon, g_posBits);
    uint8_t pos[48], data[80], frame[128];
    time_t now = time(nullptr);
    const size_t pn = ms::encodePosition(lat, lon, static_cast<int32_t>(f.altitude), now > 1600000000 ? now : 0,
                                         g_posBits >= 32 ? 0 : g_posBits, pos, sizeof(pos));
    const size_t dn = encodeDataFor(ms::kPortPosition, pos, pn, false, 0, data, sizeof(data));
    const uint32_t id = newId();
    const size_t fn = buildFrame(ms::kBroadcast, id, false, ms::kDefaultHopLimit, 0, nullptr, data, dn, frame);
    if (fn) enqueue(frame, fn, id, ms::kBroadcast, false);
}

// The radio's answer to the frame in flight.
void onTxResult(const c5::LoraTxInfo& r) {
    if (g_inFlightIdx < 0) return;
    Out& o = g_q[g_inFlightIdx];
    g_inFlightIdx = -1;
    if (!o.live) return;
    const uint32_t now = millis();
    switch (r.result) {
    case 0:  // sent
        ++o.tries;
        if (o.needAck) {
            setState(o.id, Sent::OnAir);
            o.dueMs = now + kRetryMs;
        } else {
            setState(o.id, Sent::OnAir);
            o.live = false;
        }
        break;
    case 2:  // duty cycle: try when the airtime is back
        o.dueMs = now + r.waitMs + 200;
        break;
    case 4:  // too long
        setState(o.id, Sent::Failed);
        o.live = false;
        break;
    default:  // busy, not receiving, timeout: again shortly, a few times
        if (++o.refusals > 5) {
            setState(o.id, Sent::Failed);
            o.live = false;
        } else {
            o.dueMs = now + 2000;
        }
        break;
    }
}

void pumpQueue() {
    const uint32_t now = millis();
    if (g_inFlight) {
        if (c5::loraTxSeq() != g_txSeqAt) {
            g_inFlight = false;
            onTxResult(c5::loraTxInfo());
        } else if (now - g_inFlightMs > 15000) {  // no answer over the link: free it, the slot tries again
            g_inFlight = false;
            if (g_inFlightIdx >= 0) g_q[g_inFlightIdx].dueMs = now + 2000;
            g_inFlightIdx = -1;
        }
        if (g_inFlight) return;
    }
    if (!radioUp()) return;
    for (int i = 0; i < kQueue; ++i) {
        Out& o = g_q[i];
        if (!o.live) continue;
        if (o.waitKey) {
            const Node* n = findNode(o.dest);
            if (n && n->hasKey) {
                const size_t fn = buildFrame(o.dest, o.id, true, ms::kDefaultHopLimit, -1, n->publicKey, o.data,
                                             o.dataLen, o.frame);
                if (fn == 0) {
                    setState(o.id, Sent::Failed);
                    o.live = false;
                    continue;
                }
                o.len = static_cast<uint8_t>(fn);
                o.waitKey = false;
                o.dueMs = now;
                setState(o.id, Sent::Queued);
            } else if (static_cast<int32_t>(now - o.dueMs) >= 0) {
                setState(o.id, Sent::NoKey);
                o.live = false;
            }
            continue;
        }
        if (static_cast<int32_t>(now - o.dueMs) < 0) continue;
        if (o.needAck && o.tries >= kTries) {  // no ack after the last try
            setState(o.id, Sent::Failed);
            o.live = false;
            continue;
        }
        g_txSeqAt = c5::loraTxSeq();
        c5::loraTx(o.frame, o.len, static_cast<int8_t>(g_dbm));
        g_inFlight = true;
        g_inFlightIdx = i;
        g_inFlightMs = now;
        return;
    }
}

// ---- receiving ----

void onNodeInfo(Node& n, const ms::Header& h, const ms::Data& d, bool toUs) {
    ms::User u;
    if (!ms::parseUser(d.payload, d.payloadLen, u)) return;
    strlcpy(n.shortName, u.shortName, sizeof(n.shortName));
    strlcpy(n.longName, u.longName, sizeof(n.longName));
    n.hwModel = u.hwModel;
    n.role = u.role;
    n.hasUser = true;
    if (u.hasPublicKey) {
        memcpy(n.publicKey, u.publicKey, 32);
        n.hasKey = true;
        rememberKey(h.from, u.publicKey, u.longName[0] ? u.longName : u.shortName);
    }
    // Asked for ours: answer that node (not everybody), at most every two minutes.
    if (d.wantResponse && (toUs || h.dest == ms::kBroadcast) && !repliedRecently(h.from)) sendNodeInfo(h.from, false);
}

void onPacket(const c5::LoraPktInfo& pk, const uint8_t* payload, uint8_t len) {
    if (!g_running || !pk.crcOk) return;
    ms::Header h;
    if (!ms::parseHeader(payload, len, h)) return;
    g_cur = &g_log[g_logHead];
    *g_cur = LogEntry{};
    g_cur->ms = millis();
    g_cur->from = h.from;
    g_cur->dest = h.dest;
    g_cur->id = h.id;
    g_cur->channel = h.channel;
    g_cur->len = len;
    g_cur->hops = h.hops();
    g_cur->rssi = pk.rssi;
    g_logHead = (g_logHead + 1) % 12;
    if (g_logN < 12) ++g_logN;
    if (h.from == g_myNum) {  // one of ours, repeated by another node
        logWhat("ours, repeated");
        ChatLine* c = lineById(h.id);
        if (c && c->peer == 0) {
            if (c->relays < 255) ++c->relays;
            if (c->state == Sent::OnAir) c->state = Sent::Relayed;
            ++g_changes;
        }
        return;
    }
    const bool toUs = h.dest == g_myNum;
    if (g_dedup.seen(h.from, h.id)) {  // the same packet again: a direct message re-sent wants its ack
        logWhat("again (relayed or re-sent)");
        if (toUs && h.wantAck()) resendAck(h.from, h.id);
        return;
    }
    ++g_packets;
    Node& n = nodeFor(h.from);
    n.lastMs = millis();
    n.rssi = pk.rssi;
    n.snr = pk.snr;
    n.hops = h.hops();
    n.channel = h.channel;
    ++n.packets;
    n.readable = false;
    g_orderDirty = true;
    ++g_changes;

    uint8_t plain[256];
    const size_t plen = len - ms::kHeaderLen;
    const uint8_t* body = payload + ms::kHeaderLen;
    ms::Data d;
    int chan = -1;
    bool pki = false;
    if (toUs && h.channel == 0 && plen > ms::kPkiOverhead && n.hasKey) {  // a direct message under the pair's key
        uint8_t key[32];
        if (pairKey(n.publicKey, key) && pkiDecrypt(key, h.from, h.id, body, plen, plain) &&
            ms::parseData(plain, plen - ms::kPkiOverhead, d))
            pki = true;
        memset(key, 0, sizeof(key));
    }
    if (!pki) {
        for (int i = 0; i < g_chN && chan < 0; ++i) {
            if (g_ch[i].hash != h.channel) continue;
            channelCrypt(g_ch[i], h.from, h.id, body, plen, plain);
            if (ms::parseData(plain, plen, d)) chan = i;
        }
    }
    if (!pki && chan < 0) {
        countSeen(h.channel);
        ++g_private;
        logWhat(toUs && h.channel == 0 ? (n.hasKey ? "direct: does not decrypt" : "direct: key unknown, nak")
                                       : "other channel");
        // A direct message we could not read because we lack its sender's key: say so, and ask for it.
        if (toUs && h.channel == 0 && !n.hasKey) {
            sendRouting(h.from, h.id, ms::kRoutingPkiUnknownPubkey, 0, ms::hopLimitForResponse(h.hopStart(), h.hopLimit()));
            requestKey(h.from);
        }
        return;
    }
    ++g_readable;
    n.readable = true;
    n.lastPort = d.portnum;
    {
        char w[28];
        snprintf(w, sizeof(w), "%s%s", pki ? "direct, " : "", ms::portName(d.portnum));
        logWhat(w);
    }
    if (chan >= 0) ++g_ch[chan].messages;

    if (d.portnum == ms::kPortText && d.payload && (toUs || h.dest == ms::kBroadcast)) {
        ChatLine& c = addLine();
        c.from = h.from;
        c.peer = toUs ? h.from : 0;
        c.channel = static_cast<uint8_t>(chan >= 0 ? chan : 0);
        copyText(c.text, sizeof(c.text), d.payload, d.payloadLen);
        c.rssi = pk.rssi;
        c.snr = pk.snr;
        c.hops = h.hops();
        c.id = h.id;
    } else if (d.portnum == ms::kPortNodeInfo && d.payload) {
        onNodeInfo(n, h, d, toUs);
    } else if (d.portnum == ms::kPortPosition && d.payload) {
        ms::Position p;
        if (ms::parsePosition(d.payload, d.payloadLen, p) && p.hasLatLon) {
            n.hasPos = true;
            n.latI = p.latI;
            n.lonI = p.lonI;
            n.alt = p.hasAlt ? p.altitude : 0;
            n.precisionBits = p.precisionBits;
        }
    } else if (d.portnum == ms::kPortTelemetry && d.payload) {
        ms::DeviceMetrics m;
        if (ms::parseTelemetry(d.payload, d.payloadLen, m) && m.has) {
            n.hasMetrics = true;
            n.battery = m.battery;
            n.voltage = m.voltage;
            n.channelUtil = m.channelUtil;
            n.airUtilTx = m.airUtilTx;
            n.uptime = m.uptime;
        }
    } else if (d.portnum == ms::kPortRouting && toUs && d.requestId) {  // an ack (or a nak) of ours
        uint32_t err = 0;
        ms::parseRouting(d.payload, d.payloadLen, err);
        for (Out& o : g_q) {
            if (!o.live || o.id != d.requestId || !o.needAck) continue;
            if (err == ms::kRoutingNone) {
                o.live = false;
                ChatLine* c = lineById(o.id);
                if (c) {
                    c->state = Sent::Delivered;
                    c->ackRssi = pk.rssi;
                    ++g_changes;
                }
            } else if (err == ms::kRoutingPkiUnknownPubkey) {  // it does not know our key yet
                sendNodeInfo(h.from, false);
                o.dueMs = millis() + 3000;
            } else {
                setState(o.id, Sent::Failed);
                o.live = false;
            }
        }
    }
    // A message to us that wants its ack: acknowledge it. That includes an ack that asks for one (the
    // firmware asks it for the acks of text DMs); ours never ask, so it does not go on.
    if (toUs && h.wantAck())
        sendRouting(h.from, h.id, ms::kRoutingNone, chan >= 0 ? chan : 0, ms::hopLimitForResponse(h.hopStart(), h.hopLimit()));
}

}  // namespace

// ---- public ----

void start() {
    loadSettings();
    computePrimary();
    if (!c5::available()) return;
    c5::setLoraPacketSink(&onPacket);
    g_running = true;
    startRx();
    g_announceAt = millis() + kFirstAnnounceMs;
    g_positionAt = millis() + kFirstAnnounceMs + 6000;
}

void stop() {
    if (!g_running) return;
    g_running = false;
    c5::setLoraPacketSink(nullptr);
    c5::loraStop();
    g_inFlight = false;
    g_inFlightIdx = -1;
}

void poll() {
    if (!g_running) return;
    const uint32_t now = millis();
    if (now - g_lastStartMs > kRestartMs && (c5::loraStatusMs() == 0 || now - c5::loraStatusMs() > kRestartMs))
        startRx();
    if (radioUp()) {
        if (g_announceAt && static_cast<int32_t>(now - g_announceAt) >= 0) {
            sendNodeInfo(ms::kBroadcast, false);
            g_announceAt = now + kAnnounceMs;
        }
        if (g_posBits && static_cast<int32_t>(now - g_positionAt) >= 0) {
            sendPosition();
            g_positionAt = now + kPositionMs;
        }
    }
    pumpQueue();
}

bool running() { return g_running; }
bool radioUp() {
    return c5::loraStatusMs() != 0 && millis() - c5::loraStatusMs() < 3000 && c5::loraStatus().present &&
           c5::loraStatus().running;
}

int presetIdx() {
    loadSettings();
    return g_preset;
}

void setPreset(int i) {
    loadSettings();
    if (i < 0 || i >= ms::presetCount()) return;
    g_preset = i;
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putUChar("preset", static_cast<uint8_t>(i));
        p.end();
    }
    computePrimary();
    if (g_running) {
        startRx();
        g_announceAt = millis() + kFirstAnnounceMs;  // the nodes of this preset learn about us
    }
    ++g_changes;
}

const char* presetName() {
    loadSettings();
    return ms::preset(g_preset).name;
}

uint32_t freqHz() {
    loadSettings();
    return ms::frequencyHz(ms::preset(g_preset).name, ms::preset(g_preset).bwHz);
}

uint32_t myNum() {
    loadSettings();
    return g_myNum;
}
const char* myLongName() {
    loadSettings();
    return g_long;
}
const char* myShortName() {
    loadSettings();
    return g_short;
}

void setNames(const char* longName, const char* shortName) {
    loadSettings();
    if (longName && longName[0]) strlcpy(g_long, longName, sizeof(g_long));
    if (shortName && shortName[0]) strlcpy(g_short, shortName, sizeof(g_short));
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putString("long", g_long);
        p.putString("short", g_short);
        p.end();
    }
    if (g_running) g_announceAt = millis();
    ++g_changes;
}

uint8_t positionBits() {
    loadSettings();
    return g_posBits;
}

void setPositionBits(uint8_t bits) {
    loadSettings();
    g_posBits = bits > 32 ? 32 : bits;
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putUChar("pos", g_posBits);
        p.end();
    }
    if (g_running && g_posBits) g_positionAt = millis() + 1000;
    ++g_changes;
}

int txDbm() {
    loadSettings();
    return g_dbm;
}

void setTxDbm(int dbm) {
    loadSettings();
    g_dbm = dbm < 2 ? 2 : (dbm > 22 ? 22 : dbm);
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putChar("dbm", static_cast<int8_t>(g_dbm));
        p.end();
    }
    ++g_changes;
}

void announce() {
    if (g_running) g_announceAt = millis();
}

const uint8_t* myPublicKey() {
    loadSettings();
    return g_keys ? g_pub : nullptr;
}

int channelCount() {
    loadSettings();
    return g_chN;
}
const Channel& channel(int i) {
    loadSettings();
    return g_ch[(i >= 0 && i < g_chN) ? i : 0];
}
const char* channelName(int i) {
    loadSettings();
    if (i <= 0 || i >= g_chN) return ms::preset(g_preset).name;
    return g_ch[i].name;
}

bool addChannel(const char* spec) {
    loadSettings();
    if (spec == nullptr || g_chN >= kMaxChannels) return false;
    Channel c;
    if (!makeChannel(spec, c)) return false;
    for (int i = 0; i < g_chN; ++i)
        if (g_ch[i].hash == c.hash && strcmp(channelName(i), c.name) == 0) return false;
    g_ch[g_chN] = c;
    strlcpy(g_chSpec[g_chN], spec, sizeof(g_chSpec[0]));
    ++g_chN;
    saveChannels();
    ++g_changes;
    return true;
}

bool removeChannel(int i) {
    loadSettings();
    if (i < 1 || i >= g_chN) return false;
    for (int k = i; k < g_chN - 1; ++k) {
        g_ch[k] = g_ch[k + 1];
        memcpy(g_chSpec[k], g_chSpec[k + 1], sizeof(g_chSpec[0]));
    }
    --g_chN;
    for (int k = 0; k < g_chatN; ++k) {  // the chat keeps pointing at the right channels
        ChatLine& c = g_chat[k];
        if (c.peer != 0) continue;
        if (c.channel == i) c.channel = 0xFF;
        else if (c.channel > i && c.channel != 0xFF) --c.channel;
    }
    saveChannels();
    ++g_changes;
    return true;
}

uint32_t packets() { return g_packets; }
uint32_t readable() { return g_readable; }
uint32_t privatePkts() { return g_private; }

int nodeCount() { return g_nodeN; }
const Node& node(int i) {
    sortNodes();
    if (i < 0) i = 0;
    if (i >= g_nodeN) i = g_nodeN > 0 ? g_nodeN - 1 : 0;
    return g_nodes[g_order[i]];
}

const Node* findNode(uint32_t num) {
    for (int i = 0; i < g_nodeN; ++i)
        if (g_nodes[i].num == num) return &g_nodes[i];
    return nullptr;
}

void nodeLabel(const Node& n, char* out, unsigned size) {
    if (n.longName[0]) snprintf(out, size, "%s", n.longName);
    else if (n.shortName[0]) snprintf(out, size, "%s", n.shortName);
    else snprintf(out, size, "!%08lx", static_cast<unsigned long>(n.num));
}

void numLabel(uint32_t num, char* out, unsigned size) {
    if (num == myNum()) {
        snprintf(out, size, "%s", g_long);
        return;
    }
    const Node* n = findNode(num);
    const char* known = cachedName(num);
    if (n && (n->hasUser || known == nullptr)) nodeLabel(*n, out, size);
    else if (known) snprintf(out, size, "%s", known);
    else snprintf(out, size, "!%08lx", static_cast<unsigned long>(num));
}

int32_t distanceM(const Node& n) {
    const nmea::Fix& f = gps::fix();
    if (!n.hasPos || !(gps::begun() && gps::receiving() && f.valid)) return -1;
    return static_cast<int32_t>(geo::distanceMeters(f.lat, f.lon, n.latI / 1e7, n.lonI / 1e7) + 0.5);
}

int seenCount() { return g_seenN; }
const ChannelSeen& seen(int i) { return g_seen[(i >= 0 && i < g_seenN) ? i : 0]; }

int chatCount() { return g_chatN; }
const ChatLine& chat(int i) {
    if (i < 0) i = 0;
    if (i >= g_chatN) i = g_chatN > 0 ? g_chatN - 1 : 0;
    return g_chat[(g_chatHead - g_chatN + i + kMaxChat * 2) % kMaxChat];
}

bool sendText(uint8_t chan, uint32_t peer, const char* text) {
    loadSettings();
    if (!g_running || text == nullptr) return false;
    const size_t tn = strlen(text);
    if (tn == 0 || tn > kMaxText) return false;
    if (peer == 0 && chan >= g_chN) return false;
    if (freeSlot() == nullptr) return false;
    uint8_t data[224];
    const size_t dn = encodeDataFor(ms::kPortText, reinterpret_cast<const uint8_t*>(text), tn, false, 0, data,
                                    sizeof(data));
    if (dn == 0) return false;
    const uint32_t id = newId();
    ChatLine& c = addLine();
    c.from = g_myNum;
    c.peer = peer;
    c.channel = peer ? 0 : chan;
    c.mine = true;
    copyText(c.text, sizeof(c.text), reinterpret_cast<const uint8_t*>(text), tn);
    c.id = id;
    c.state = Sent::Queued;
    if (peer == 0) {  // to the channel
        uint8_t frame[kMaxFrame];
        const size_t fn = buildFrame(ms::kBroadcast, id, false, ms::kDefaultHopLimit, chan, nullptr, data, dn, frame);
        if (fn == 0 || !enqueue(frame, fn, id, ms::kBroadcast, false)) c.state = Sent::Failed;
        return true;
    }
    // A direct message: under the pair's key, acknowledged. Without the key yet, ask for it and wait.
    Out* o = freeSlot();
    *o = Out{};
    o->id = id;
    o->dest = peer;
    o->needAck = true;
    o->live = true;
    const Node* n = findNode(peer);
    const uint8_t* peerKey = n && n->hasKey ? n->publicKey : cachedKey(peer);
    if (peerKey && g_keys) {
        const size_t fn = buildFrame(peer, id, true, ms::kDefaultHopLimit, -1, peerKey, data, dn, o->frame);
        if (fn == 0) {
            o->live = false;
            c.state = Sent::Failed;
            return true;
        }
        o->len = static_cast<uint8_t>(fn);
        o->dueMs = millis();
    } else {
        memcpy(o->data, data, dn);
        o->dataLen = static_cast<uint8_t>(dn);
        o->waitKey = true;
        o->dueMs = millis() + kKeyWaitMs;
        requestKey(peer);
    }
    return true;
}

bool keyKnown(uint32_t num) {
    const Node* n = findNode(num);
    return (n && n->hasKey) || cachedKey(num) != nullptr;
}

void requestKey(uint32_t peer) {
    if (!g_running || peer == 0 || peer == ms::kBroadcast) return;
    sendNodeInfo(peer, true);
}

uint32_t changes() { return g_changes; }

int logCount() { return g_logN; }
bool logEntry(int i, uint32_t& ageMs, uint32_t& from, uint32_t& dest, uint32_t& id, uint8_t& channel, uint8_t& len,
              uint8_t& hops, int8_t& rssi, const char*& what) {
    if (i < 0 || i >= g_logN) return false;
    const LogEntry& e = g_log[(g_logHead - g_logN + i + 24) % 12];
    ageMs = millis() - e.ms;
    from = e.from;
    dest = e.dest;
    id = e.id;
    channel = e.channel;
    len = e.len;
    hops = e.hops;
    rssi = e.rssi;
    what = e.what;
    return true;
}

bool x25519TestPublic(const uint8_t priv[32], uint8_t pub[32]) { return x25519(pub, priv, nullptr); }
bool x25519TestShared(const uint8_t priv[32], const uint8_t peer[32], uint8_t shared[32]) {
    return x25519(shared, priv, peer);
}
bool pkiTestDecrypt(const uint8_t key[32], uint32_t from, uint32_t id, const uint8_t* in, size_t len, uint8_t* out) {
    return pkiDecrypt(key, from, id, in, len, out);
}

}  // namespace meshtool

// ---- console ----------------------------------------------------------------------------------

namespace {

namespace mt = ::mantis::meshtool;
namespace ms = ::mantis::mesh;

bool hexIs(const uint8_t* b, const char* want) {
    for (size_t i = 0; want[2 * i]; ++i) {
        unsigned v;
        if (sscanf(want + 2 * i, "%2x", &v) != 1 || b[i] != v) return false;
    }
    return true;
}

void fromHex(const char* s, uint8_t* out) {
    for (size_t i = 0; s[2 * i]; ++i) {
        unsigned v = 0;
        sscanf(s + 2 * i, "%2x", &v);
        out[i] = static_cast<uint8_t>(v);
    }
}

// The decryption of the channels (AES-CTR, NIST SP 800-38A), the public channel's hash, and the direct
// messages: X25519 against RFC 7748 and a whole message encrypted by an independent implementation
// (AES-256-CCM, pycryptodome) under the RFC's shared secret.
void selfTest(Output& out) {
    const uint8_t key[16] = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    uint8_t ctr[16] = {0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff};
    const uint8_t pt[32] = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96, 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a,
                            0xae, 0x2d, 0x8a, 0x57, 0x1e, 0x03, 0xac, 0x9c, 0x9e, 0xb7, 0x6f, 0xac, 0x45, 0xaf, 0x8e, 0x51};
    const uint8_t ct[32] = {0x87, 0x4d, 0x61, 0x91, 0xb6, 0x20, 0xe3, 0x26, 0x1b, 0xef, 0x68, 0x64, 0x99, 0x0d, 0xb6, 0xce,
                            0x98, 0x06, 0xf6, 0x6b, 0x79, 0x70, 0xfd, 0xff, 0x86, 0x17, 0x18, 0x7b, 0xb9, 0xff, 0xfd, 0xff};
    uint8_t outb[32], stream[16];
    size_t off = 0;
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    mbedtls_aes_setkey_enc(&ctx, key, 128);
    mbedtls_aes_crypt_ctr(&ctx, sizeof(pt), &off, ctr, stream, pt, outb);
    mbedtls_aes_free(&ctx);
    uint8_t dk[16];
    ms::defaultKey(dk);
    const uint8_t h = ms::channelHash("LongFast", dk, 16);
    out.printf("  AES-128-CTR (NIST SP 800-38A F.5.1): %s; LongFast channel hash %u (expected 8): %s\r\n",
               memcmp(outb, ct, 32) == 0 ? "PASS" : "FAIL", h, h == 8 ? "PASS" : "FAIL");

    uint8_t alicePriv[32], bobPriv[32], alicePub[32], shared[32], pub[32];
    fromHex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", alicePriv);
    fromHex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", bobPriv);
    fromHex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a", alicePub);
    const bool pubOk = mt::x25519TestPublic(alicePriv, pub) && memcmp(pub, alicePub, 32) == 0;
    const bool sharedOk = mt::x25519TestShared(bobPriv, alicePub, shared) &&
                          hexIs(shared, "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
    out.printf("  X25519 (RFC 7748 6.1): public key %s, shared secret %s\r\n", pubOk ? "PASS" : "FAIL",
               sharedOk ? "PASS" : "FAIL");
    static const uint8_t blob[20] = {0xF3, 0xF5, 0x86, 0xE4, 0xDD, 0xF4, 0x18, 0x83, 0x3E, 0xB7,
                                     0x79, 0x88, 0xEB, 0xDD, 0x73, 0x13, 0x88, 0x77, 0x66, 0x55};
    uint8_t pairKeyBuf[32], plain[16] = {};
    mbedtls_sha256(shared, 32, pairKeyBuf, 0);
    const uint8_t want[8] = {0x08, 0x01, 0x12, 0x04, 'c', 'i', 'a', 'o'};  // Data{text, "ciao"}
    const bool dmOk = mt::pkiTestDecrypt(pairKeyBuf, 0xA1B2C3D4u, 0x01020304u, blob, sizeof(blob), plain) &&
                      memcmp(plain, want, sizeof(want)) == 0;
    out.printf("  direct message (AES-256-CCM, independent vector): %s; our key pair: %s\r\n", dmOk ? "PASS" : "FAIL",
               mt::myPublicKey() ? "ready" : "MISSING");
}

void printNodes(Output& out) {
    for (int i = 0; i < mt::nodeCount() && i < 12; ++i) {
        const mt::Node& n = mt::node(i);
        char label[40];
        mt::nodeLabel(n, label, sizeof(label));
        out.printf("   !%08lx %-16s %4d dBm SNR %3d, %u hops, %lus ago, ch 0x%02X%s%s\r\n", static_cast<unsigned long>(n.num),
                   label, n.rssi, n.snr, n.hops, static_cast<unsigned long>((millis() - n.lastMs) / 1000), n.channel,
                   n.readable ? "" : " (private)", n.hasKey ? ", key" : "");
        if (n.hasUser) {  // short name, hardware, role: the ones known
            const char* parts[3] = {n.shortName, ms::hwModelName(n.hwModel), ms::roleName(n.role)};
            char line[64] = "";
            for (const char* s : parts) {
                if (!s[0]) continue;
                if (line[0]) strlcat(line, ", ", sizeof(line));
                strlcat(line, s, sizeof(line));
            }
            if (line[0]) out.printf("     %s\r\n", line);
        }
        if (n.readable) out.printf("     last: %s\r\n", ms::portName(n.lastPort));
        if (n.hasPos)
            out.printf("     position %.5f, %.5f, %ld m\r\n", n.latI / 1e7, n.lonI / 1e7, static_cast<long>(n.alt));
        if (n.hasMetrics)
            out.printf("     battery %lu%%, %.2f V, channel %.1f%%, tx %.1f%%, up %lus\r\n",
                       static_cast<unsigned long>(n.battery), n.voltage, n.channelUtil, n.airUtilTx,
                       static_cast<unsigned long>(n.uptime));
    }
}

const char* stateText(mt::Sent s) {
    switch (s) {
    case mt::Sent::Queued: return "queued";
    case mt::Sent::OnAir: return "sent";
    case mt::Sent::Relayed: return "relayed";
    case mt::Sent::Delivered: return "delivered";
    case mt::Sent::Failed: return "failed";
    case mt::Sent::NoKey: return "no key";
    default: return "";
    }
}

void printChat(Output& out) {
    for (int i = 0; i < mt::chatCount(); ++i) {
        const mt::ChatLine& c = mt::chat(i);
        char who[40], where[40];
        mt::numLabel(c.from, who, sizeof(who));
        if (c.peer) {
            char peer[40];
            mt::numLabel(c.peer, peer, sizeof(peer));
            snprintf(where, sizeof(where), "direct %s", peer);
        } else {
            snprintf(where, sizeof(where), "%s", c.channel < mt::channelCount() ? mt::channelName(c.channel) : "?");
        }
        out.printf("   %5s [%s] %s: %s%s%s\r\n", c.time, where, who, c.text, c.mine ? "  - " : "",
                   c.mine ? stateText(c.state) : "");
    }
}

uint32_t parseNode(const char* s) {
    if (s[0] == '!') return static_cast<uint32_t>(strtoul(s + 1, nullptr, 16));
    for (int i = 0; i < mt::nodeCount(); ++i) {
        const mt::Node& n = mt::node(i);
        if (equalsIgnoreCase(s, n.shortName) || equalsIgnoreCase(s, n.longName)) return n.num;
    }
    return 0;
}

void joinArgs(int from, int argc, const char* const argv[], char* out, size_t cap) {
    out[0] = '\0';
    for (int i = from; i < argc; ++i) {
        if (i > from) strlcat(out, " ", cap);
        strlcat(out, argv[i], cap);
    }
}

void cmdMesh(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc >= 2 ? argv[1] : "";
    char text[220];
    if (equalsIgnoreCase(sub, "start")) {
        mt::start();
        out.printf("  listening: %s, %.4f MHz, as %s (!%08lx)\r\n", mt::presetName(), mt::freqHz() / 1000000.0,
                   mt::myLongName(), static_cast<unsigned long>(mt::myNum()));
        return;
    }
    if (equalsIgnoreCase(sub, "stop")) {
        mt::stop();
        out.println("  stopped");
        return;
    }
    if (equalsIgnoreCase(sub, "preset") && argc >= 3) {
        for (int i = 0; i < ms::presetCount(); ++i)
            if (equalsIgnoreCase(argv[2], ms::preset(i).name) || atoi(argv[2]) == i + 1) {
                mt::setPreset(i);
                out.printf("  %s, %.4f MHz\r\n", mt::presetName(), mt::freqHz() / 1000000.0);
                return;
            }
        out.println("  presets: LongFast LongSlow LongModerate MediumSlow MediumFast ShortSlow ShortFast ShortTurbo");
        return;
    }
    if (equalsIgnoreCase(sub, "send") && argc >= 3) {
        joinArgs(2, argc, argv, text, sizeof(text));
        out.println(mt::sendText(0, 0, text) ? "  queued on the public channel" : "  not sent (not running, empty or too long)");
        return;
    }
    if (equalsIgnoreCase(sub, "chsend") && argc >= 4) {
        joinArgs(3, argc, argv, text, sizeof(text));
        out.println(mt::sendText(static_cast<uint8_t>(atoi(argv[2])), 0, text) ? "  queued" : "  not sent");
        return;
    }
    if (equalsIgnoreCase(sub, "dm") && argc >= 4) {
        const uint32_t peer = parseNode(argv[2]);
        if (peer == 0) {
            out.println("  no such node (use !xxxxxxxx or its name)");
            return;
        }
        joinArgs(3, argc, argv, text, sizeof(text));
        out.println(mt::sendText(0, peer, text) ? "  queued (waits for the ack)" : "  not sent");
        return;
    }
    if (equalsIgnoreCase(sub, "name") && argc >= 3) {
        mt::setNames(argv[2], argc >= 4 ? argv[3] : nullptr);
        out.printf("  %s (%s), announced\r\n", mt::myLongName(), mt::myShortName());
        return;
    }
    if (equalsIgnoreCase(sub, "pos") && argc >= 3) {
        if (equalsIgnoreCase(argv[2], "off")) mt::setPositionBits(0);
        else if (equalsIgnoreCase(argv[2], "approx")) mt::setPositionBits(13);
        else if (equalsIgnoreCase(argv[2], "precise")) mt::setPositionBits(32);
        out.printf("  position: %s\r\n", mt::positionBits() == 0 ? "not shared"
                                         : mt::positionBits() >= 32 ? "precise"
                                                                    : "rounded");
        return;
    }
    if (equalsIgnoreCase(sub, "power") && argc >= 3) {
        mt::setTxDbm(atoi(argv[2]));
        out.printf("  %d dBm\r\n", mt::txDbm());
        return;
    }
    if (equalsIgnoreCase(sub, "info")) {
        mt::announce();
        out.println("  node info queued");
        return;
    }
    if (equalsIgnoreCase(sub, "key") && argc >= 3) {
        const uint32_t peer = parseNode(argv[2]);
        mt::requestKey(peer);
        out.println(peer ? "  asked" : "  no such node");
        return;
    }
    if (equalsIgnoreCase(sub, "chan")) {
        if (argc >= 4 && equalsIgnoreCase(argv[2], "add")) {
            joinArgs(3, argc, argv, text, sizeof(text));
            out.println(mt::addChannel(text) ? "  added" : "  not added: name [key in base64 or hex] (at most 3)");
        } else if (argc >= 4 && equalsIgnoreCase(argv[2], "del")) {
            out.println(mt::removeChannel(atoi(argv[3])) ? "  removed" : "  no such channel (the public one stays)");
        }
        for (int i = 0; i < mt::channelCount(); ++i) {
            const mt::Channel& c = mt::channel(i);
            out.printf("   %d %-12s hash 0x%02X, %u-byte key, %lu messages\r\n", i, mt::channelName(i), c.hash, c.keyLen,
                       static_cast<unsigned long>(c.messages));
        }
        return;
    }
    if (equalsIgnoreCase(sub, "selftest")) {
        selfTest(out);
        return;
    }
    if (equalsIgnoreCase(sub, "log")) {
        for (int i = 0; i < mt::logCount(); ++i) {
            uint32_t age, from, dest, id;
            uint8_t ch, len, hops;
            int8_t rssi;
            const char* what;
            if (!mt::logEntry(i, age, from, dest, id, ch, len, hops, rssi, what)) break;
            char to[12];
            if (dest == ms::kBroadcast) strlcpy(to, "all", sizeof(to));
            else snprintf(to, sizeof(to), "!%08lx", static_cast<unsigned long>(dest));
            out.printf("   %4lus !%08lx > %-9s id %08lx ch 0x%02X %3u B %u hop %4d dBm  %s\r\n",
                       static_cast<unsigned long>(age / 1000), static_cast<unsigned long>(from), to,
                       static_cast<unsigned long>(id), ch, len, hops, rssi, what);
        }
        return;
    }
    out.printf("  %s, %.4f MHz, %s; packets %lu (read %lu, other channels %lu), %d nodes\r\n", mt::presetName(),
               mt::freqHz() / 1000000.0, mt::running() ? "listening" : "stopped",
               static_cast<unsigned long>(mt::packets()), static_cast<unsigned long>(mt::readable()),
               static_cast<unsigned long>(mt::privatePkts()), mt::nodeCount());
    out.printf("  this node: %s (%s), !%08lx, key %s, position %s, %d dBm\r\n", mt::myLongName(), mt::myShortName(),
               static_cast<unsigned long>(mt::myNum()), mt::myPublicKey() ? "ready" : "missing",
               mt::positionBits() == 0 ? "not shared" : mt::positionBits() >= 32 ? "precise" : "rounded", mt::txDbm());
    printNodes(out);
    printChat(out);
    out.println("  mesh start | stop | preset <n> | send <text> | chsend <ch> <text> | dm <node> <text> | name <long> "
                "[short] | pos off|approx|precise | power <dBm> | info | key <node> | chan [add|del] | log | selftest");
}

class MeshtasticTool : public Tool {
public:
    const char* id() const override { return "meshtastic"; }
    const char* title() const override { return "Meshtastic"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    void begin(CommandTable& commands) override {
        meshtool::g_chat.data();  // the table in PSRAM, before any other task can touch it
        meshtool::g_nodes.data();  // the table in PSRAM, before any other task can touch it
        meshtool::g_q.data();  // the table in PSRAM, before any other task can touch it
        if (!c5::available()) return;  // runs on the board that drives the C5
        commands.add({"mesh", "[start | stop | preset | send | dm | name | pos | chan | selftest ...]",
                      "Meshtastic: the nodes, the chat; send to a channel or a node", cmdMesh, this});
    }
    void loop() override { meshtool::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::MeshtasticTool;
MANTIS_TOOL(MeshtasticTool)

#endif  // MANTIS_HAS_DISPLAY
