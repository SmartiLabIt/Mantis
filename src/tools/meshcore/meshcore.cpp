// Mantis - tool "meshcore": a MeshCore node that reads the mesh and takes part in it. See meshcore.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
// Only on the board with the display: it drives the C5's radio over the link and keeps the tables here.
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "meshcore.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/aes.h>
#include <mbedtls/bignum.h>
#include <mbedtls/ecp.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>
#include <mbedtls/sha512.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#if __has_include(<Ed25519.h>)
#include <Ed25519.h>  // rweather/Crypto: the display board, the one that talks MeshCore
#define MANTIS_MESHCORE_TALK 1
#else
#define MANTIS_MESHCORE_TALK 0
#endif

#include "core/psram.h"
#include "core/clock.h"
#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_geo.h"
#include "mantis_loramsg.h"
#include "mantis_meshcore.h"
#include "tools/gps/gps.h"
#include "tools/gps/zones.h"
#include "tools/link/link.h"

namespace mantis {

namespace meshcoretool {

namespace {

namespace mc = ::mantis::meshcore;

constexpr uint32_t kRestartMs = 2500;
constexpr char kPrefs[] = "meshcore";
constexpr int kTypes = 16;
constexpr uint32_t kFirstAdvertMs = 4000;  // after the radio is up: a zero-hop advert to the neighbours
constexpr uint32_t kRetryMs = 25000;       // a direct message without ack goes again after this
constexpr int kTries = 3;
constexpr int kQueue = 8;
constexpr size_t kMaxText = 140;
constexpr size_t kMaxFrame = 253;
constexpr int kKeys = 24;                  // contacts kept on the device (key + name)

bool g_running = false;
bool g_loaded = false;
int g_preset = 0;
uint32_t g_lastStartMs = 0;
uint32_t g_changes = 0;

// this node
uint8_t g_seed[32] = {};
uint8_t g_pub[32] = {};
uint8_t g_scalar[32] = {};
bool g_haveId = false;
char g_name[33] = "";
uint8_t g_loc = 0;
int g_dbm = 20;

uint32_t g_packets = 0, g_decoded = 0, g_notMc = 0;
uint32_t g_typeCount[kTypes] = {};
PsramArray<Node, kMaxNodes> g_nodes;  // in PSRAM (core/psram.h)
int g_nodeN = 0;
int g_order[kMaxNodes];  // indexes into g_nodes, most recently heard first
bool g_orderDirty = true;
PsramArray<ChatLine, kMaxChat> g_chat;  // in PSRAM (core/psram.h)
int g_chatN = 0, g_chatHead = 0;
uint32_t g_chatSeq = 0;
Channel g_channels[kMaxChannels];
int g_channelN = 0;
char g_specs[kMaxChannels][72];  // what was typed for each added channel (kept in NVS)
LogLine g_log[kMaxLog];
int g_logN = 0, g_logHead = 0;
OtherChannel g_other[kMaxOther];
int g_otherN = 0;
::mantis::loramsg::Dedup g_dedup;  // packet ids: a packet relayed by several repeaters counts once

// Contacts kept on the device: their key and name, for direct messages after a restart too.
struct Contact {
    uint8_t key[32] = {};
    char name[24] = "";
};
Contact g_contacts[kKeys];  // internal RAM: saved to the NVS (the flash) straight from here
int g_contactN = 0;

// What goes out. A direct message keeps its text: each try is built again (the attempt number changes
// the plaintext, so also the ack it expects).
struct Out {
    bool live = false;
    uint8_t frame[kMaxFrame];
    uint8_t len = 0;
    uint32_t id = 0;          // the packet id of the frame (mc::packetId), to see it repeated
    uint32_t lineSeq = 0;     // the chat line it belongs to (0 = none)
    bool dm = false;
    uint8_t peerKey[32] = {};
    char text[kMaxText + 1] = "";
    uint32_t timestamp = 0;
    uint32_t acks[kTries] = {};  // the ack expected for each try
    uint8_t tries = 0;
    uint8_t refusals = 0;
    uint32_t dueMs = 0;
};
PsramArray<Out, kQueue> g_q;  // in PSRAM (core/psram.h)
bool g_inFlight = false;
int g_inFlightIdx = -1;
uint32_t g_txSeqAt = 0;
uint32_t g_inFlightMs = 0;
uint32_t g_advertAt = 0;

struct Received {  // direct messages taken in: a retry of one is acked again, not shown twice
    uint32_t peer = 0, timestamp = 0;
};
Received g_received[8];
int g_receivedHead = 0;

// ---- crypto ----

void sha256(const uint8_t* in, size_t len, uint8_t out[32]) { mbedtls_sha256(in, len, out, 0); }

int rng(void*, unsigned char* out, size_t n) {
    esp_fill_random(out, n);
    return 0;
}

bool x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t u[32]) {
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
    bool ok = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_CURVE25519) == 0 && mbedtls_mpi_read_binary_le(&d, k, 32) == 0 &&
              mbedtls_ecp_point_read_binary(&grp, &P, u, 32) == 0 && mbedtls_ecp_mul(&grp, &R, &d, &P, rng, nullptr) == 0;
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

// An Ed25519 public key (the Edwards y) as the Montgomery u that X25519 takes: u = (1 + y) / (1 - y) mod p.
bool edToMontgomery(const uint8_t ed[32], uint8_t u[32]) {
    mbedtls_mpi p, y, num, den, inv, res;
    mbedtls_mpi_init(&p);
    mbedtls_mpi_init(&y);
    mbedtls_mpi_init(&num);
    mbedtls_mpi_init(&den);
    mbedtls_mpi_init(&inv);
    mbedtls_mpi_init(&res);
    uint8_t yb[32];
    memcpy(yb, ed, 32);
    yb[31] &= 0x7F;  // the sign of x is not part of y
    bool ok = mbedtls_mpi_lset(&p, 1) == 0 && mbedtls_mpi_shift_l(&p, 255) == 0 && mbedtls_mpi_sub_int(&p, &p, 19) == 0 &&
              mbedtls_mpi_read_binary_le(&y, yb, 32) == 0 && mbedtls_mpi_add_int(&num, &y, 1) == 0 &&
              mbedtls_mpi_lset(&den, 1) == 0 && mbedtls_mpi_sub_mpi(&den, &den, &y) == 0 &&
              mbedtls_mpi_mod_mpi(&den, &den, &p) == 0 && mbedtls_mpi_inv_mod(&inv, &den, &p) == 0 &&
              mbedtls_mpi_mul_mpi(&res, &num, &inv) == 0 && mbedtls_mpi_mod_mpi(&res, &res, &p) == 0 &&
              mbedtls_mpi_write_binary_le(&res, u, 32) == 0;
    mbedtls_mpi_free(&p);
    mbedtls_mpi_free(&y);
    mbedtls_mpi_free(&num);
    mbedtls_mpi_free(&den);
    mbedtls_mpi_free(&inv);
    mbedtls_mpi_free(&res);
    return ok;
}

void scalarFromSeed(const uint8_t seed[32], uint8_t scalar[32]) {
    uint8_t h[64];
    mbedtls_sha512(seed, 32, h, 0);
    memcpy(scalar, h, 32);
    scalar[0] &= 248;
    scalar[31] &= 63;
    scalar[31] |= 64;
    memset(h, 0, sizeof(h));
}

// The pair key MeshCore uses between two nodes: X25519 of our scalar and their key made Montgomery.
bool pairSecretWith(const uint8_t scalar[32], const uint8_t peer[32], uint8_t secret[32]) {
    uint8_t u[32];
    return edToMontgomery(peer, u) && x25519(secret, scalar, u);
}

struct SecretCache {
    uint8_t peer[32];
    uint8_t secret[32];
    bool used = false;
};
SecretCache g_secrets[4];
int g_secretNext = 0;

bool pairSecret(const uint8_t peer[32], uint8_t secret[32]) {
    if (!g_haveId) return false;
    for (const SecretCache& c : g_secrets)
        if (c.used && memcmp(c.peer, peer, 32) == 0) {
            memcpy(secret, c.secret, 32);
            return true;
        }
    if (!pairSecretWith(g_scalar, peer, secret)) return false;
    SecretCache& c = g_secrets[g_secretNext];
    g_secretNext = (g_secretNext + 1) % 4;
    memcpy(c.peer, peer, 32);
    memcpy(c.secret, secret, 32);
    c.used = true;
    return true;
}

// MAC (HMAC-SHA256 under the 32-byte secret, 2 bytes) then AES-128-ECB with zero padding, as MeshCore.
size_t encryptThenMac(const uint8_t secret[32], const uint8_t* in, size_t len, uint8_t* out) {
    const size_t enc = (len + 15) / 16 * 16;
    uint8_t block[16];
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    mbedtls_aes_setkey_enc(&ctx, secret, 128);
    for (size_t i = 0; i < enc; i += 16) {
        memset(block, 0, 16);
        memcpy(block, in + i, len - i < 16 ? len - i : 16);
        mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_ENCRYPT, block, out + 2 + i);
    }
    mbedtls_aes_free(&ctx);
    uint8_t mac[32];
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), secret, 32, out + 2, enc, mac);
    memcpy(out, mac, 2);
    return 2 + enc;
}

bool macThenDecrypt(const uint8_t secret[32], const uint8_t* mac, const uint8_t* cipher, size_t len, uint8_t* out) {
    if (len == 0 || len % 16) return false;
    uint8_t m[32];
    if (mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), secret, 32, cipher, len, m) != 0) return false;
    if (memcmp(m, mac, 2) != 0) return false;
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    int rc = mbedtls_aes_setkey_dec(&ctx, secret, 128);
    for (size_t i = 0; rc == 0 && i < len; i += 16) rc = mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_DECRYPT, cipher + i, out + i);
    mbedtls_aes_free(&ctx);
    return rc == 0;
}

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t nowSecs() {
    const time_t t = time(nullptr);
    return t > 1600000000 ? static_cast<uint32_t>(t) : static_cast<uint32_t>(millis() / 1000);
}

// ---- settings ----

bool makeChannel(const char* spec, Channel& c) {
    c = Channel{};
    while (*spec == ' ') ++spec;
    if (spec[0] == '#') {
        size_t n = strlen(spec);
        while (n > 1 && spec[n - 1] == ' ') --n;
        if (n < 2 || n >= sizeof(c.name)) return false;
        memcpy(c.name, spec, n);
        c.name[n] = '\0';
        uint8_t h[32];
        sha256(reinterpret_cast<const uint8_t*>(c.name), n, h);
        memcpy(c.key, h, 16);
        c.keyLen = 16;
    } else {
        const char* sp = strchr(spec, ' ');
        if (sp == nullptr || sp == spec || static_cast<size_t>(sp - spec) >= sizeof(c.name)) return false;
        memcpy(c.name, spec, sp - spec);
        c.name[sp - spec] = '\0';
        while (*sp == ' ') ++sp;
        char keyText[72];
        strlcpy(keyText, sp, sizeof(keyText));
        size_t k = strlen(keyText);
        while (k > 0 && keyText[k - 1] == ' ') keyText[--k] = '\0';
        c.keyLen = static_cast<uint8_t>(mc::decodeKey(keyText, c.key));
        if (c.keyLen == 0) return false;
    }
    uint8_t h[32];
    sha256(c.key, c.keyLen, h);
    c.hash = h[0];
    return true;
}

void setPublic() {
    Channel& c = g_channels[0];
    c = Channel{};
    strlcpy(c.name, "Public", sizeof(c.name));
    mc::publicKey(c.key);
    c.keyLen = 16;
    uint8_t h[32];
    sha256(c.key, c.keyLen, h);
    c.hash = h[0];
    g_specs[0][0] = '\0';
    g_channelN = 1;
}

void saveChannels() {
    Preferences p;
    if (!p.begin(kPrefs, false)) return;
    for (int i = 1; i < kMaxChannels; ++i) {
        char k[4] = {'c', 'h', static_cast<char>('0' + i), '\0'};
        if (i < g_channelN) p.putString(k, g_specs[i]);
        else if (p.isKey(k)) p.remove(k);
    }
    p.end();
}

void saveContacts() {
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putBytes("contacts", g_contacts, sizeof(Contact) * g_contactN);
        p.end();
    }
}

const Contact* contactFor(const uint8_t* prefix, size_t len) {
    for (int i = 0; i < g_contactN; ++i)
        if (memcmp(g_contacts[i].key, prefix, len) == 0) return &g_contacts[i];
    return nullptr;
}

void rememberContact(const uint8_t key[32], const char* name) {
    int slot = -1;
    for (int i = 0; i < g_contactN; ++i)
        if (memcmp(g_contacts[i].key, key, 32) == 0) slot = i;
    if (slot >= 0 && strncmp(g_contacts[slot].name, name, sizeof(g_contacts[0].name) - 1) == 0) return;
    if (slot < 0) {
        if (g_contactN == kKeys) {  // full: the oldest learned goes
            memmove(g_contacts, g_contacts + 1, sizeof(Contact) * (kKeys - 1));
            --g_contactN;
        }
        slot = g_contactN++;
        memcpy(g_contacts[slot].key, key, 32);
    }
    strlcpy(g_contacts[slot].name, name, sizeof(g_contacts[slot].name));
    saveContacts();
}

void loadSettings() {
    if (g_loaded) return;
    g_loaded = true;
    setPublic();
    Preferences p;
    if (p.begin(kPrefs, false)) {
        g_preset = p.getUChar("preset", 0);
        g_loc = p.getUChar("loc", 0);
        g_dbm = p.getChar("dbm", 20);
        for (int i = 1; i < kMaxChannels; ++i) {
            char k[4] = {'c', 'h', static_cast<char>('0' + i), '\0'};
            if (!p.isKey(k)) continue;
            char spec[72];
            p.getString(k, spec, sizeof(spec));
            if (g_channelN < kMaxChannels && makeChannel(spec, g_channels[g_channelN])) {
                strlcpy(g_specs[g_channelN], spec, sizeof(g_specs[0]));
                ++g_channelN;
            }
        }
#if MANTIS_MESHCORE_TALK
        // The identity: an Ed25519 seed made once. A key starting 00 or FF is not allowed (those are
        // reserved hashes): make another.
        if (!p.isKey("seed") || p.getBytes("seed", g_seed, 32) != 32) {
            do {
                esp_fill_random(g_seed, 32);
                Ed25519::derivePublicKey(g_pub, g_seed);
            } while (g_pub[0] == 0x00 || g_pub[0] == 0xFF);
            p.putBytes("seed", g_seed, 32);
        }
        Ed25519::derivePublicKey(g_pub, g_seed);
        scalarFromSeed(g_seed, g_scalar);
        g_haveId = true;
#endif
        snprintf(g_name, sizeof(g_name), "Mantis %02X%02X", g_pub[0], g_pub[1]);
        if (p.isKey("name")) p.getString("name", g_name, sizeof(g_name));
        if (p.isKey("contacts") && p.getBytesLength("contacts") % sizeof(Contact) == 0) {
            const size_t n = p.getBytesLength("contacts") / sizeof(Contact);
            g_contactN = static_cast<int>(n > kKeys ? kKeys : n);
            p.getBytes("contacts", g_contacts, sizeof(Contact) * g_contactN);
        }
        p.end();
    }
    if (g_preset < 0 || g_preset >= mc::presetCount()) g_preset = 0;
    if (g_dbm < 2 || g_dbm > 22) g_dbm = 20;
}

uint8_t bwCode(uint32_t bwHz) {
    if (bwHz >= 500000u) return 0x06;
    if (bwHz >= 250000u) return 0x05;
    if (bwHz >= 125000u) return 0x04;
    return 0x03;  // 62.5 kHz
}

void startRx() {
    const mc::Preset& p = mc::preset(g_preset);
    c5::loraStart(p.freqHz, p.sf, bwCode(p.bwHz), mc::kSync, mc::kPreamble);
    g_lastStartMs = millis();
    g_inFlight = false;
}

void hex(const uint8_t* b, size_t n, char* out) {
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; ++i) {
        out[2 * i] = d[b[i] >> 4];
        out[2 * i + 1] = d[b[i] & 15];
    }
    out[2 * n] = '\0';
}

Node& nodeFor(const uint8_t* key) {
    for (int i = 0; i < g_nodeN; ++i)
        if (memcmp(g_nodes[i].pubKey, key, 32) == 0) return g_nodes[i];
    int slot = g_nodeN;
    if (g_nodeN < kMaxNodes) {
        ++g_nodeN;
    } else {  // full: reuse the one heard longest ago
        slot = 0;
        for (int i = 1; i < g_nodeN; ++i)
            if (g_nodes[i].lastMs < g_nodes[slot].lastMs) slot = i;
    }
    g_nodes[slot] = Node{};
    memcpy(g_nodes[slot].pubKey, key, 32);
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

// A name for a one-byte (or longer) key hash: the node's name when exactly one known node matches, else
// the hash in hex.
void hashLabel(const uint8_t* h, uint8_t len, char* out, size_t size) {
    if (g_haveId && memcmp(g_pub, h, len) == 0) {
        snprintf(out, size, "%s", g_name);
        return;
    }
    bool amb = false;
    const Node* n = findNode(h, len, &amb);
    if (n && !amb && n->name[0]) {
        snprintf(out, size, "%s", n->name);
        return;
    }
    char hx[8];
    hex(h, len > 3 ? 3 : len, hx);
    snprintf(out, size, "%s", hx);
}

void addLog(const mc::Packet& p, const c5::LoraPktInfo& pk, const char* text) {
    LogLine& l = g_log[g_logHead];
    l = LogLine{};
    l.ms = millis();
    l.type = p.payloadType();
    l.route = p.routeType();
    l.hops = p.flood() ? p.hopCount : 0;
    l.rssi = pk.rssi;
    strlcpy(l.text, text, sizeof(l.text));
    g_logHead = (g_logHead + 1) % kMaxLog;
    if (g_logN < kMaxLog) ++g_logN;
}

void countOther(uint8_t hash) {
    for (int i = 0; i < g_otherN; ++i)
        if (g_other[i].hash == hash) {
            ++g_other[i].packets;
            return;
        }
    if (g_otherN < kMaxOther) {
        g_other[g_otherN].hash = hash;
        g_other[g_otherN].packets = 1;
        ++g_otherN;
    }
}

bool openGroup(const Channel& c, const mc::GroupInfo& g, uint8_t* out) {
    uint8_t secret[32] = {};
    memcpy(secret, c.key, c.keyLen);
    return macThenDecrypt(secret, g.mac, g.cipher, g.cipherLen, out);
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

void copyText(char* dst, size_t cap, const char* text, size_t n) {
    const size_t k = n < cap - 1 ? n : cap - 1;
    memcpy(dst, text, k);
    dst[k] = '\0';
    for (size_t i = 0; i < k; ++i)
        if (static_cast<uint8_t>(dst[i]) < 0x20) dst[i] = ' ';
}

ChatLine* lineBySeq(uint32_t seq) {
    for (int i = 0; i < g_chatN; ++i) {
        ChatLine& c = g_chat[(g_chatHead - 1 - i + kMaxChat * 2) % kMaxChat];
        if (c.seq == seq) return &c;
    }
    return nullptr;
}

ChatLine* lineById(uint32_t id) {
    for (int i = 0; i < g_chatN; ++i) {
        ChatLine& c = g_chat[(g_chatHead - 1 - i + kMaxChat * 2) % kMaxChat];
        if (c.mine && c.id == id) return &c;
    }
    return nullptr;
}

void setState(uint32_t seq, Sent s) {
    ChatLine* c = lineBySeq(seq);
    if (c && c->state != s) {
        c->state = s;
        ++g_changes;
    }
}

// ---- sending ----

size_t frameOf(uint8_t route, uint8_t type, const uint8_t* payload, size_t plen, uint8_t* out) {
    if (2 + plen > kMaxFrame) return 0;
    out[0] = static_cast<uint8_t>((type << 2) | route);
    out[1] = 0;  // no path yet (1-byte hashes)
    memcpy(out + 2, payload, plen);
    return 2 + plen;
}

uint32_t idOf(const uint8_t* frame, size_t len) {
    mc::Packet p;
    return mc::parsePacket(frame, len, p) ? mc::packetId(p) : 0;
}

Out* freeSlot() {
    for (Out& o : g_q)
        if (!o.live) return &o;
    return nullptr;
}

bool enqueue(const uint8_t* frame, size_t len, uint32_t lineSeq) {
    Out* o = freeSlot();
    if (o == nullptr || len == 0) return false;
    *o = Out{};
    memcpy(o->frame, frame, len);
    o->len = static_cast<uint8_t>(len);
    o->id = idOf(frame, len);
    o->lineSeq = lineSeq;
    o->dueMs = millis();
    o->live = true;
    return true;
}

// Our advert, signed: key, time, signature, then the type (chat), the position if shared, the name.
void sendAdvert(bool flood) {
#if MANTIS_MESHCORE_TALK
    if (!g_haveId) return;
    uint8_t app[32];
    size_t an = 0;
    uint8_t flags = mc::TypeChat | 0x80;
    int32_t lat = 0, lon = 0;
    const nmea::Fix& f = gps::fix();
    if (g_loc && gps::begun() && gps::receiving() && f.valid && zones::inside(f.lat, f.lon) < 0) {
        double la = f.lat, lo = f.lon;
        if (g_loc == 1) {  // rounded to two decimals, about a kilometre
            la = std::round(la * 100.0) / 100.0;
            lo = std::round(lo * 100.0) / 100.0;
        }
        lat = static_cast<int32_t>(la * 1e6);
        lon = static_cast<int32_t>(lo * 1e6);
        flags |= 0x10;
    }
    app[an++] = flags;
    if (flags & 0x10) {
        memcpy(app + an, &lat, 4);
        memcpy(app + an + 4, &lon, 4);
        an += 8;
    }
    const size_t nameLen = strnlen(g_name, sizeof(app) - an);
    memcpy(app + an, g_name, nameLen);
    an += nameLen;
    uint8_t payload[100 + 32];
    const uint32_t ts = nowSecs();
    memcpy(payload, g_pub, 32);
    memcpy(payload + 32, &ts, 4);
    uint8_t msg[32 + 4 + 32];
    memcpy(msg, g_pub, 32);
    memcpy(msg + 32, &ts, 4);
    memcpy(msg + 36, app, an);
    Ed25519::sign(payload + 36, g_seed, g_pub, msg, 36 + an);
    memcpy(payload + 100, app, an);
    uint8_t frame[kMaxFrame];
    const size_t fn = frameOf(flood ? mc::Flood : mc::Direct, mc::Advert, payload, 100 + an, frame);
    if (fn) enqueue(frame, fn, 0);
#else
    (void)flood;
#endif
}

// A direct message, try `attempt`: the plaintext is time, attempt, text; the ack is the first 4 bytes of
// SHA-256 of that plaintext and our key.
size_t buildDm(Out& o, uint8_t attempt, uint8_t* frame) {
    uint8_t secret[32];
    if (!pairSecret(o.peerKey, secret)) return 0;
    uint8_t plain[5 + kMaxText + 2];
    const size_t tn = strlen(o.text);
    memcpy(plain, &o.timestamp, 4);
    plain[4] = static_cast<uint8_t>(attempt & 3);
    memcpy(plain + 5, o.text, tn);
    uint8_t h[32], ackIn[5 + kMaxText + 32];
    memcpy(ackIn, plain, 5 + tn);
    memcpy(ackIn + 5 + tn, g_pub, 32);
    sha256(ackIn, 5 + tn + 32, h);
    if (attempt < kTries) o.acks[attempt] = le32(h);
    uint8_t payload[2 + 2 + 5 + kMaxText + 16];
    payload[0] = o.peerKey[0];
    payload[1] = g_pub[0];
    const size_t en = encryptThenMac(secret, plain, 5 + tn, payload + 2);
    memset(secret, 0, sizeof(secret));
    return frameOf(mc::Flood, mc::TxtMsg, payload, 2 + en, frame);
}

// The answer to a direct message that came by flood: the path it took (so the sender can reach us
// directly) with the ack inside, encrypted for the sender; or, when it came direct, a plain ack.
void sendAck(const uint8_t senderKey[32], const mc::Packet& p, const uint8_t ack[6]) {
    uint8_t frame[kMaxFrame];
    size_t fn = 0;
    if (p.flood()) {
        uint8_t secret[32];
        if (!pairSecret(senderKey, secret)) return;
        uint8_t data[1 + mc::kMaxPath + 1 + 6];
        size_t dn = 0;
        data[dn++] = p.pathLenByte;
        memcpy(data + dn, p.path, p.pathBytes);
        dn += p.pathBytes;
        data[dn++] = mc::Ack;
        memcpy(data + dn, ack, 6);
        dn += 6;
        uint8_t payload[2 + 2 + sizeof(data) + 16];
        payload[0] = senderKey[0];
        payload[1] = g_pub[0];
        const size_t en = encryptThenMac(secret, data, dn, payload + 2);
        memset(secret, 0, sizeof(secret));
        fn = frameOf(mc::Flood, mc::PathRet, payload, 2 + en, frame);
    } else {
        fn = frameOf(mc::Flood, mc::Ack, ack, 6, frame);
    }
    if (fn) enqueue(frame, fn, 0);
}

bool ackMatches(uint32_t ack) {
    for (Out& o : g_q) {
        if (!o.live || !o.dm) continue;
        for (int t = 0; t < kTries; ++t) {
            if (o.acks[t] == 0 || o.acks[t] != ack) continue;
            ChatLine* c = lineBySeq(o.lineSeq);
            if (c) {
                c->state = Sent::Delivered;
                ++g_changes;
            }
            o.live = false;
            return true;
        }
    }
    return false;
}

void onTxResult(const c5::LoraTxInfo& r) {
    if (g_inFlightIdx < 0) return;
    Out& o = g_q[g_inFlightIdx];
    g_inFlightIdx = -1;
    if (!o.live) return;
    const uint32_t now = millis();
    switch (r.result) {
    case 0:  // sent
        ++o.tries;
        if (o.lineSeq) setState(o.lineSeq, Sent::OnAir);
        if (o.dm) o.dueMs = now + kRetryMs;
        else o.live = false;
        break;
    case 2:  // duty cycle: try when the airtime is back
        o.dueMs = now + r.waitMs + 200;
        break;
    case 4:  // too long
        if (o.lineSeq) setState(o.lineSeq, Sent::Failed);
        o.live = false;
        break;
    default:  // busy, not receiving, timeout: again shortly, a few times
        if (++o.refusals > 5) {
            if (o.lineSeq) setState(o.lineSeq, Sent::Failed);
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
        } else if (now - g_inFlightMs > 15000) {
            g_inFlight = false;
            if (g_inFlightIdx >= 0) g_q[g_inFlightIdx].dueMs = now + 2000;
            g_inFlightIdx = -1;
        }
        if (g_inFlight) return;
    }
    if (!radioUp()) return;
    for (int i = 0; i < kQueue; ++i) {
        Out& o = g_q[i];
        if (!o.live || static_cast<int32_t>(now - o.dueMs) < 0) continue;
        if (o.dm) {
            if (o.tries >= kTries) {  // no ack after the last try
                if (o.lineSeq) setState(o.lineSeq, Sent::Failed);
                o.live = false;
                continue;
            }
            const size_t fn = buildDm(o, o.tries, o.frame);
            if (fn == 0) {
                if (o.lineSeq) setState(o.lineSeq, Sent::Failed);
                o.live = false;
                continue;
            }
            o.len = static_cast<uint8_t>(fn);
            o.id = idOf(o.frame, fn);
            ChatLine* c = lineBySeq(o.lineSeq);
            if (c) c->id = o.id;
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

void onAdvert(const mc::Packet& p, const c5::LoraPktInfo& pk) {
    mc::AdvertInfo a;
    if (!mc::parseAdvert(p.payload, p.payloadLen, a)) {
        addLog(p, pk, "advert (malformed)");
        return;
    }
    ++g_decoded;
    Node& n = nodeFor(a.pubKey);
    if (a.name[0]) strlcpy(n.name, a.name, sizeof(n.name));
    n.type = a.type;
    n.hasLocation = a.hasLocation && !(a.latE6 == 0 && a.lonE6 == 0);
    n.latE6 = a.latE6;
    n.lonE6 = a.lonE6;
    n.advertTime = a.timestamp;
    n.lastMs = millis();
    n.rssi = pk.rssi;
    n.snr = pk.snr;
    n.flood = p.flood();
    n.hops = p.flood() ? p.hopCount : 0;
    n.hashSize = p.hashSize;
    n.pathN = static_cast<uint8_t>(p.flood() ? (p.hopCount < kMaxPathKept ? p.hopCount : kMaxPathKept) : 0);
    memcpy(n.path, p.path, static_cast<size_t>(n.pathN) * p.hashSize);
    ++n.adverts;
    g_orderDirty = true;
    if (n.type == mc::TypeChat || n.type == mc::TypeRoom) rememberContact(a.pubKey, n.name);
    char label[40], line[56];
    nodeLabel(n, label, sizeof(label));
    const char* type = mc::nodeTypeName(n.type);
    snprintf(line, sizeof(line), "%s%s%s%s", label, type[0] ? " (" : "", type, type[0] ? ")" : "");
    addLog(p, pk, line);
}

void onGroup(const mc::Packet& p, const c5::LoraPktInfo& pk) {
    mc::GroupInfo g;
    if (!mc::parseGroup(p.payload, p.payloadLen, g)) {
        addLog(p, pk, "malformed");
        return;
    }
    uint8_t plain[mc::kMaxPayload];
    for (int i = 0; i < g_channelN; ++i) {
        Channel& c = g_channels[i];
        if (c.hash != g.channelHash || !openGroup(c, g, plain)) continue;
        ++g_decoded;
        ++c.messages;
        char line[56];
        if (p.payloadType() == mc::GrpTxt) {
            mc::TextInfo t;
            if (!mc::parseText(plain, g.cipherLen, t)) return;
            char sender[33];
            const char* body;
            size_t bodyLen;
            if (!mc::splitSender(t.text, t.textLen, sender, sizeof(sender), body, bodyLen))
                strlcpy(sender, "?", sizeof(sender));
            ChatLine& l = addLine();
            l.channel = static_cast<uint8_t>(i);
            strlcpy(l.sender, sender, sizeof(l.sender));
            copyText(l.text, sizeof(l.text), body, bodyLen);
            l.rssi = pk.rssi;
            l.snr = pk.snr;
            l.hops = p.flood() ? p.hopCount : 0;
            snprintf(line, sizeof(line), "[%s] %s: %.*s", c.name, sender, static_cast<int>(bodyLen > 30 ? 30 : bodyLen),
                     body);
        } else {
            snprintf(line, sizeof(line), "%s: %u bytes of data", c.name, static_cast<unsigned>(g.cipherLen));
        }
        addLog(p, pk, line);
        return;
    }
    countOther(g.channelHash);
    char line[56];
    snprintf(line, sizeof(line), "channel 0x%02X (key not known)", g.channelHash);
    addLog(p, pk, line);
}

// The candidate senders of a message to us: known keys whose first byte is the source hash.
int candidates(uint8_t src, const uint8_t* out[8]) {
    int n = 0;
    for (int i = 0; i < g_nodeN && n < 8; ++i)
        if (g_nodes[i].pubKey[0] == src) out[n++] = g_nodes[i].pubKey;
    for (int i = 0; i < g_contactN && n < 8; ++i) {
        if (g_contacts[i].key[0] != src) continue;
        bool dup = false;
        for (int k = 0; k < n; ++k) dup = dup || memcmp(out[k], g_contacts[i].key, 32) == 0;
        if (!dup) out[n++] = g_contacts[i].key;
    }
    return n;
}

void onToUs(const mc::Packet& p, const c5::LoraPktInfo& pk, const mc::AddressedInfo& ad) {
    const uint8_t* keys[8];
    const int nk = candidates(ad.src, keys);
    uint8_t plain[mc::kMaxPayload];
    const uint8_t* mac = p.payload + 2;
    const uint8_t* cipher = p.payload + 4;
    for (int k = 0; k < nk; ++k) {
        uint8_t secret[32];
        if (!pairSecret(keys[k], secret) || !macThenDecrypt(secret, mac, cipher, ad.cipherLen, plain)) continue;
        const uint8_t* sender = keys[k];
        char who[40];
        hashLabel(sender, 32, who, sizeof(who));
        ++g_decoded;
        if (p.payloadType() == mc::TxtMsg) {
            mc::TextInfo t;
            if (!mc::parseText(plain, ad.cipherLen, t) || (t.txtType != 0 && t.txtType != 2)) {
                addLog(p, pk, "direct, not plain text");
                return;
            }
            // the ack: SHA-256 of time, flags and text with the sender's key; then the attempt byte
            uint8_t in[5 + mc::kMaxPayload + 32], h[32];
            memcpy(in, plain, 5 + t.textLen);
            memcpy(in + 5 + t.textLen, sender, 32);
            sha256(in, 5 + t.textLen + 32, h);
            uint8_t ack[6];
            memcpy(ack, h, 4);
            ack[4] = 5 + t.textLen + 1 < ad.cipherLen ? plain[5 + t.textLen + 1] : 0;
            ack[5] = static_cast<uint8_t>(esp_random());
            sendAck(sender, p, ack);
            const uint32_t peer = le32(sender);
            bool seen = false;
            for (const Received& r : g_received) seen = seen || (r.peer == peer && r.timestamp == t.timestamp);
            if (!seen) {
                g_received[g_receivedHead] = {peer, t.timestamp};
                g_receivedHead = (g_receivedHead + 1) % 8;
                ChatLine& l = addLine();
                l.peer = peer;
                strlcpy(l.sender, who, sizeof(l.sender));
                const size_t skip = t.txtType == 2 ? 4 : 0;  // signed text: a 4-byte key prefix first
                copyText(l.text, sizeof(l.text), t.text + skip, t.textLen > skip ? t.textLen - skip : 0);
                l.rssi = pk.rssi;
                l.snr = pk.snr;
                l.hops = p.flood() ? p.hopCount : 0;
            }
            char line[56];
            snprintf(line, sizeof(line), "%s > you%s", who, seen ? " (again)" : "");
            addLog(p, pk, line);
        } else if (p.payloadType() == mc::PathRet) {  // a returned path, with the ack of ours inside
            const uint8_t plen = plain[0];
            const size_t pathBytes = static_cast<size_t>(plen & 63) * ((plen >> 6) + 1);
            const size_t at = 1 + pathBytes;
            bool acked = false;
            if (at + 5 <= ad.cipherLen && plain[at] == mc::Ack) acked = ackMatches(le32(plain + at + 1));
            char line[56];
            snprintf(line, sizeof(line), "%s > you: path%s", who, acked ? " + ack" : "");
            addLog(p, pk, line);
        } else {
            char line[56];
            snprintf(line, sizeof(line), "%s > you", who);
            addLog(p, pk, line);
        }
        return;
    }
    char a[34];
    hashLabel(&ad.src, 1, a, sizeof(a));
    char line[56];
    snprintf(line, sizeof(line), "%s > you (key not known)", a);
    addLog(p, pk, line);
}

void onPacket(const c5::LoraPktInfo& pk, const uint8_t* payload, uint8_t len) {
    if (!g_running || !pk.crcOk) return;
    mc::Packet p;
    if (!mc::parsePacket(payload, len, p) || p.version() != 0) {
        ++g_notMc;
        ++g_changes;
        return;
    }
    const uint32_t id = mc::packetId(p);
    ChatLine* ours = lineById(id);
    if (ours) {  // one of ours, repeated by a repeater
        if (ours->relays < 255) ++ours->relays;
        if (ours->state == Sent::OnAir && ours->peer == 0) ours->state = Sent::Relayed;
        ++g_changes;
        return;
    }
    if (g_dedup.seen(id, 0)) return;  // the same packet relayed again
    ++g_packets;
    ++g_typeCount[p.payloadType()];
    ++g_changes;
    char line[56], a[34], b[34];
    switch (p.payloadType()) {
    case mc::Advert:
        if (g_haveId && p.payloadLen >= 32 && memcmp(p.payload, g_pub, 32) == 0) {
            addLog(p, pk, "ours, repeated");
            break;
        }
        onAdvert(p, pk);
        break;
    case mc::GrpTxt:
    case mc::GrpData:
        onGroup(p, pk);
        break;
    case mc::TxtMsg:
    case mc::Req:
    case mc::Response:
    case mc::PathRet: {
        mc::AddressedInfo ad;
        if (!mc::parseAddressed(p.payload, p.payloadLen, ad)) {
            addLog(p, pk, "malformed");
            break;
        }
        if (g_haveId && ad.dest == g_pub[0]) {
            onToUs(p, pk, ad);
            break;
        }
        hashLabel(&ad.src, 1, a, sizeof(a));
        hashLabel(&ad.dest, 1, b, sizeof(b));
        snprintf(line, sizeof(line), "%s > %s, %u bytes", a, b, static_cast<unsigned>(ad.cipherLen));
        addLog(p, pk, line);
        break;
    }
    case mc::Ack:
        if (p.payloadLen >= 4 && ackMatches(le32(p.payload))) addLog(p, pk, "the ack of ours");
        else addLog(p, pk, "ack");
        break;
    case mc::AnonReq: {
        mc::AnonInfo an;
        if (!mc::parseAnon(p.payload, p.payloadLen, an)) {
            addLog(p, pk, "malformed");
            break;
        }
        hashLabel(an.pubKey, 4, a, sizeof(a));
        hashLabel(&an.dest, 1, b, sizeof(b));
        snprintf(line, sizeof(line), "%s > %s", a, b);
        addLog(p, pk, line);
        break;
    }
    case mc::Trace: {
        mc::TraceInfo t;
        if (mc::parseTrace(p.payload, p.payloadLen, t)) snprintf(line, sizeof(line), "%u hops to trace", t.hops);
        else strlcpy(line, "malformed", sizeof(line));
        addLog(p, pk, line);
        break;
    }
    case mc::Control: {
        mc::ControlInfo c;
        if (!mc::parseControl(p.payload, p.payloadLen, c)) strlcpy(line, "malformed", sizeof(line));
        else if (c.subType == 0x8) strlcpy(line, "discover request", sizeof(line));
        else if (c.subType == 0x9) {
            hashLabel(c.key, 4, a, sizeof(a));
            const char* type = mc::nodeTypeName(c.nodeType);
            snprintf(line, sizeof(line), "discover reply: %s%s%s, SNR %d", a, type[0] ? " " : "", type, c.snrX4 / 4);
        } else snprintf(line, sizeof(line), "sub-type %u", c.subType);
        addLog(p, pk, line);
        break;
    }
    default:
        snprintf(line, sizeof(line), "%u bytes", static_cast<unsigned>(p.payloadLen));
        addLog(p, pk, line);
        break;
    }
}

}  // namespace

// ---- public ----

void start() {
    loadSettings();
    if (!c5::available()) return;
    c5::setLoraPacketSink(&onPacket);
    g_running = true;
    startRx();
    g_advertAt = g_haveId ? millis() + kFirstAdvertMs : 0;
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
    if (g_advertAt && radioUp() && static_cast<int32_t>(now - g_advertAt) >= 0) {
        sendAdvert(false);  // zero hop: the neighbours learn about us
        g_advertAt = 0;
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
    if (i < 0 || i >= mc::presetCount()) return;
    g_preset = i;
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putUChar("preset", static_cast<uint8_t>(i));
        p.end();
    }
    if (g_running) {
        startRx();
        if (g_haveId) g_advertAt = millis() + kFirstAdvertMs;
    }
    ++g_changes;
}

const char* presetName() {
    loadSettings();
    return mc::preset(g_preset).name;
}

const uint8_t* myKey() {
    loadSettings();
    return g_haveId ? g_pub : nullptr;
}
bool canTalk() { return MANTIS_MESHCORE_TALK != 0; }
const char* myName() {
    loadSettings();
    return g_name;
}

void setName(const char* name) {
    loadSettings();
    if (name == nullptr || name[0] == '\0') return;
    strlcpy(g_name, name, sizeof(g_name));
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putString("name", g_name);
        p.end();
    }
    if (g_running && g_haveId) g_advertAt = millis();
    ++g_changes;
}

uint8_t locationMode() {
    loadSettings();
    return g_loc;
}

void setLocationMode(uint8_t mode) {
    loadSettings();
    g_loc = mode > 2 ? 0 : mode;
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putUChar("loc", g_loc);
        p.end();
    }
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

void advert(bool flood) {
    if (g_running) sendAdvert(flood);
}

uint32_t packets() { return g_packets; }
uint32_t decoded() { return g_decoded; }
uint32_t typeCount(uint8_t t) { return g_typeCount[t & 0x0F]; }
uint32_t notMeshCore() { return g_notMc; }

int nodeCount() { return g_nodeN; }
const Node& node(int i) {
    sortNodes();
    if (i < 0) i = 0;
    if (i >= g_nodeN) i = g_nodeN > 0 ? g_nodeN - 1 : 0;
    return g_nodes[g_order[i]];
}

const Node* findNode(const uint8_t* prefix, uint8_t len, bool* ambiguous) {
    const Node* found = nullptr;
    int matches = 0;
    for (int i = 0; i < g_nodeN; ++i)
        if (memcmp(g_nodes[i].pubKey, prefix, len) == 0) {
            if (found == nullptr) found = &g_nodes[i];
            ++matches;
        }
    if (ambiguous) *ambiguous = matches > 1;
    return found;
}

uint32_t peerOf(const Node& n) { return le32(n.pubKey); }

const Node* findPeer(uint32_t peer) {
    uint8_t p[4];
    memcpy(p, &peer, 4);
    return findNode(p, 4);
}

void nodeLabel(const Node& n, char* out, unsigned size) {
    if (n.name[0]) {
        snprintf(out, size, "%s", n.name);
        return;
    }
    char hx[9];
    hex(n.pubKey, 4, hx);
    snprintf(out, size, "%s", hx);
}

void peerLabel(uint32_t peer, char* out, unsigned size) {
    uint8_t p[4];
    memcpy(p, &peer, 4);
    const Node* n = findNode(p, 4);
    if (n && n->name[0]) {
        snprintf(out, size, "%s", n->name);
        return;
    }
    const Contact* c = contactFor(p, 4);
    if (c && c->name[0]) {
        snprintf(out, size, "%s", c->name);
        return;
    }
    char hx[9];
    hex(p, 4, hx);
    snprintf(out, size, "%s", hx);
}

int32_t distanceM(const Node& n) {
    const nmea::Fix& f = gps::fix();
    if (!n.hasLocation || !(gps::begun() && gps::receiving() && f.valid)) return -1;
    return static_cast<int32_t>(geo::distanceMeters(f.lat, f.lon, n.latE6 / 1e6, n.lonE6 / 1e6) + 0.5);
}

int chatCount() { return g_chatN; }
const ChatLine& chat(int i) {
    if (i < 0) i = 0;
    if (i >= g_chatN) i = g_chatN > 0 ? g_chatN - 1 : 0;
    return g_chat[(g_chatHead - g_chatN + i + kMaxChat * 2) % kMaxChat];
}

bool sendText(uint8_t chan, uint32_t peer, const char* text) {
    loadSettings();
    if (!g_running || !g_haveId || text == nullptr || !MANTIS_MESHCORE_TALK) return false;
    const size_t tn = strlen(text);
    if (tn == 0 || tn > kMaxText) return false;
    Out* o = freeSlot();
    if (o == nullptr) return false;
    if (peer == 0) {  // to a channel: "name: text", encrypted with the channel key
        if (chan >= g_channelN) return false;
        uint8_t plain[5 + 33 + 2 + kMaxText];
        const uint32_t ts = nowSecs();
        memcpy(plain, &ts, 4);
        plain[4] = 0;
        const int n = snprintf(reinterpret_cast<char*>(plain + 5), sizeof(plain) - 5, "%s: %s", g_name, text);
        uint8_t secret[32] = {};
        memcpy(secret, g_channels[chan].key, g_channels[chan].keyLen);
        uint8_t payload[1 + 2 + sizeof(plain) + 16];
        payload[0] = g_channels[chan].hash;
        const size_t en = encryptThenMac(secret, plain, 5 + static_cast<size_t>(n), payload + 1);
        uint8_t frame[kMaxFrame];
        const size_t fn = frameOf(mc::Flood, mc::GrpTxt, payload, 1 + en, frame);
        if (fn == 0) return false;
        ChatLine& l = addLine();
        l.channel = chan;
        l.mine = true;
        strlcpy(l.sender, g_name, sizeof(l.sender));
        copyText(l.text, sizeof(l.text), text, tn);
        l.state = Sent::Queued;
        l.id = idOf(frame, fn);
        if (!enqueue(frame, fn, l.seq)) l.state = Sent::Failed;
        return true;
    }
    uint8_t p4[4];
    memcpy(p4, &peer, 4);
    const Node* n = findNode(p4, 4);
    const uint8_t* key = n ? n->pubKey : nullptr;
    if (key == nullptr) {
        const Contact* c = contactFor(p4, 4);
        if (c) key = c->key;
    }
    if (key == nullptr) return false;
    ChatLine& l = addLine();
    l.peer = peer;
    l.mine = true;
    strlcpy(l.sender, g_name, sizeof(l.sender));
    copyText(l.text, sizeof(l.text), text, tn);
    l.state = Sent::Queued;
    *o = Out{};
    o->live = true;
    o->dm = true;
    memcpy(o->peerKey, key, 32);
    strlcpy(o->text, text, sizeof(o->text));
    o->timestamp = nowSecs();
    o->lineSeq = l.seq;
    o->dueMs = millis();
    return true;
}

int channelCount() {
    loadSettings();
    return g_channelN;
}
const Channel& channel(int i) {
    loadSettings();
    return g_channels[(i >= 0 && i < g_channelN) ? i : 0];
}

bool addChannel(const char* spec) {
    loadSettings();
    if (spec == nullptr || g_channelN >= kMaxChannels) return false;
    Channel c;
    if (!makeChannel(spec, c)) return false;
    for (int i = 0; i < g_channelN; ++i)
        if (g_channels[i].keyLen == c.keyLen && memcmp(g_channels[i].key, c.key, c.keyLen) == 0) return false;
    g_channels[g_channelN] = c;
    strlcpy(g_specs[g_channelN], spec, sizeof(g_specs[0]));
    ++g_channelN;
    saveChannels();
    ++g_changes;
    return true;
}

bool removeChannel(int i) {
    loadSettings();
    if (i < 1 || i >= g_channelN) return false;
    for (int k = i; k < g_channelN - 1; ++k) {
        g_channels[k] = g_channels[k + 1];
        memcpy(g_specs[k], g_specs[k + 1], sizeof(g_specs[0]));
    }
    --g_channelN;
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

int logCount() { return g_logN; }
const LogLine& logLine(int i) {
    if (i < 0) i = 0;
    if (i >= g_logN) i = g_logN > 0 ? g_logN - 1 : 0;
    return g_log[(g_logHead - g_logN + i + kMaxLog * 2) % kMaxLog];
}
int otherCount() { return g_otherN; }
const OtherChannel& other(int i) { return g_other[(i >= 0 && i < g_otherN) ? i : 0]; }
uint32_t changes() { return g_changes; }

bool pairSecretTest(const uint8_t seed[32], const uint8_t peerPub[32], uint8_t secret[32]) {
    uint8_t scalar[32];
    scalarFromSeed(seed, scalar);
    return pairSecretWith(scalar, peerPub, secret);
}

bool publicFromSeedTest(const uint8_t seed[32], uint8_t pub[32]) {
#if MANTIS_MESHCORE_TALK
    Ed25519::derivePublicKey(pub, seed);
    return true;
#else
    (void)seed;
    (void)pub;
    return false;
#endif
}

}  // namespace meshcoretool

// ---- console ----------------------------------------------------------------------------------

namespace {

namespace mt = ::mantis::meshcoretool;
namespace mc = ::mantis::meshcore;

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

// The crypto MeshCore uses, against published vectors, a whole group message from an independent
// implementation (.NET AES-ECB, MAC checked with Python's hmac), and the pair key of two Ed25519 keys
// (MeshCore's own test key and one made by pycryptodome; the secret computed independently in Python).
void selfTest(Output& out) {
    uint8_t k[16], pt[16], ct[16];
    for (int i = 0; i < 16; ++i) {
        k[i] = static_cast<uint8_t>(i);
        pt[i] = static_cast<uint8_t>(i * 0x11);
    }
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    mbedtls_aes_setkey_enc(&ctx, k, 128);
    mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_ENCRYPT, pt, ct);
    mbedtls_aes_free(&ctx);
    const bool aesOk = hexIs(ct, "69c4e0d86a7b0430d8cdb78070b4c55a");  // FIPS-197 C.1
    uint8_t mac[32];
    const char* msg = "what do ya want for nothing?";
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), reinterpret_cast<const uint8_t*>("Jefe"), 4,
                    reinterpret_cast<const uint8_t*>(msg), strlen(msg), mac);
    const bool hmacOk = hexIs(mac, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");  // RFC 4231
    out.printf("  AES-128 (FIPS-197): %s; HMAC-SHA256 (RFC 4231): %s\r\n", aesOk ? "PASS" : "FAIL",
               hmacOk ? "PASS" : "FAIL");
    const mt::Channel& pub = mt::channel(0);
    out.printf("  public channel hash 0x%02X (expected 0x11): %s\r\n", pub.hash, pub.hash == 0x11 ? "PASS" : "FAIL");
    uint8_t h[32];
    mbedtls_sha256(reinterpret_cast<const uint8_t*>("#test"), 5, h, 0);
    out.printf("  #test channel key (expected 9cd8fcf2...): %s\r\n",
               hexIs(h, "9cd8fcf22a47333b591d96a2b848b73f") ? "PASS" : "FAIL");
    static const uint8_t pkt[] = {0x15, 0x00, 0x11, 0xBD, 0x9C, 0x02, 0x24, 0xD7, 0x9E, 0xB9, 0xEE, 0x61, 0xF0,
                                  0x31, 0xD7, 0x45, 0x7B, 0x2A, 0x13, 0xA1, 0x60, 0xC5, 0x99, 0x43, 0x5F, 0x47,
                                  0x88, 0xC2, 0x69, 0xEB, 0x72, 0xC4, 0x72, 0x79, 0x85, 0x8F, 0xB4};
    mc::Packet p;
    mc::GroupInfo g;
    bool ok = mc::parsePacket(pkt, sizeof(pkt), p) && mc::parseGroup(p.payload, p.payloadLen, g);
    uint8_t secret[32] = {}, plain[32] = {};
    memcpy(secret, pub.key, 16);
    if (ok) {
        mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), secret, 32, g.cipher, g.cipherLen, mac);
        ok = memcmp(mac, g.mac, 2) == 0;
    }
    if (ok) {
        mbedtls_aes_init(&ctx);
        mbedtls_aes_setkey_dec(&ctx, pub.key, 128);
        for (size_t i = 0; i < g.cipherLen; i += 16)
            mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_DECRYPT, g.cipher + i, plain + i);
        mbedtls_aes_free(&ctx);
        mc::TextInfo t;
        ok = mc::parseText(plain, g.cipherLen, t) && t.textLen == 18 && memcmp(t.text, "Mantis: hello mesh", 18) == 0;
    }
    out.printf("  group message (MAC + decrypt): %s\r\n", ok ? "PASS" : "FAIL");
    uint8_t seed[32], peer[32], sec[32], pubB[32];
    for (int i = 0; i < 32; ++i) seed[i] = static_cast<uint8_t>(32 + i);
    fromHex("1ec77175b0918ed206f9ae04ec136d6d5d4315bb26305427f645b492e9350c10", peer);  // MeshCore's test key
    const bool pubOk = mt::publicFromSeedTest(seed, pubB) &&
                       hexIs(pubB, "29acbae141bccaf0b22e1a94d34d0bc7361e526d0bfe12c89794bc9322966dd7");
    const bool secOk = mt::pairSecretTest(seed, peer, sec) &&
                       hexIs(sec, "68842d3fa7de4192a24659be83dd9070af27f1994108b8fa1b5b4730bf3e7140");
    out.printf("  Ed25519 key from seed: %s; pair key (Ed25519 > X25519): %s; our identity: %s\r\n",
               pubOk ? "PASS" : "FAIL", secOk ? "PASS" : "FAIL", mt::myKey() ? "ready" : "MISSING");
}

void printNodes(Output& out) {
    for (int i = 0; i < mt::nodeCount() && i < 15; ++i) {
        const mt::Node& n = mt::node(i);
        char label[40], key[17];
        mt::nodeLabel(n, label, sizeof(label));
        for (int k = 0; k < 8; ++k) snprintf(key + 2 * k, 3, "%02x", n.pubKey[k]);
        const char* type = mc::nodeTypeName(n.type);
        out.printf("   %-9s %-20s %s %4d dBm SNR %3d, %u hop%s%s, %lus ago, %lu advert%s\r\n", type[0] ? type : "-",
                   label, key, n.rssi, n.snr, n.hops, n.hops == 1 ? "" : "s", n.flood ? "" : " (direct)",
                   static_cast<unsigned long>((millis() - n.lastMs) / 1000), static_cast<unsigned long>(n.adverts),
                   n.adverts == 1 ? "" : "s");
        if (n.hasLocation) out.printf("     position %.5f, %.5f\r\n", n.latE6 / 1e6, n.lonE6 / 1e6);
    }
}

void printChannels(Output& out) {
    for (int i = 0; i < mt::channelCount(); ++i) {
        const mt::Channel& c = mt::channel(i);
        out.printf("   %d %-16s hash 0x%02X, %u-byte key, %lu message%s\r\n", i, c.name, c.hash, c.keyLen,
                   static_cast<unsigned long>(c.messages), c.messages == 1 ? "" : "s");
    }
}

const char* stateText(mt::Sent s) {
    switch (s) {
    case mt::Sent::Queued: return "queued";
    case mt::Sent::OnAir: return "sent";
    case mt::Sent::Relayed: return "repeated";
    case mt::Sent::Delivered: return "delivered";
    case mt::Sent::Failed: return "failed";
    default: return "";
    }
}

uint32_t parsePeer(const char* s) {
    for (int i = 0; i < mt::nodeCount(); ++i) {
        const mt::Node& n = mt::node(i);
        char hx[9];
        snprintf(hx, sizeof(hx), "%02x%02x%02x%02x", n.pubKey[0], n.pubKey[1], n.pubKey[2], n.pubKey[3]);
        if (equalsIgnoreCase(s, n.name) || equalsIgnoreCase(s, hx)) return mt::peerOf(n);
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

void cmdMeshCore(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc >= 2 ? argv[1] : "";
    const mc::Preset& pr = mc::preset(mt::presetIdx());
    char text[200];
    if (equalsIgnoreCase(sub, "start")) {
        mt::start();
        out.printf("  listening: %s, %.3f MHz SF%u BW%g, as %s\r\n", pr.name, pr.freqHz / 1e6, pr.sf, pr.bwHz / 1000.0,
                   mt::myName());
        return;
    }
    if (equalsIgnoreCase(sub, "stop")) {
        mt::stop();
        out.println("  stopped");
        return;
    }
    if (equalsIgnoreCase(sub, "preset")) {
        if (argc >= 3)
            for (int i = 0; i < mc::presetCount(); ++i)
                if (equalsIgnoreCase(argv[2], mc::preset(i).name) || atoi(argv[2]) == i + 1) {
                    mt::setPreset(i);
                    const mc::Preset& n = mc::preset(i);
                    out.printf("  %s, %.3f MHz SF%u BW%g\r\n", n.name, n.freqHz / 1e6, n.sf, n.bwHz / 1000.0);
                    return;
                }
        for (int i = 0; i < mc::presetCount(); ++i) {
            const mc::Preset& n = mc::preset(i);
            out.printf("   %d %-17s %.3f MHz SF%u BW%g CR4/%u - %s\r\n", i + 1, n.name, n.freqHz / 1e6, n.sf,
                       n.bwHz / 1000.0, n.cr, n.where);
        }
        return;
    }
    if (equalsIgnoreCase(sub, "chan")) {
        if (argc >= 4 && equalsIgnoreCase(argv[2], "add")) {
            joinArgs(3, argc, argv, text, sizeof(text));
            out.println(mt::addChannel(text) ? "  added"
                                             : "  not added: use #name, or name and a 16/32-byte key in hex or base64 "
                                               "(at most 4, no duplicates)");
        } else if (argc >= 4 && equalsIgnoreCase(argv[2], "del")) {
            out.println(mt::removeChannel(atoi(argv[3])) ? "  removed" : "  no such channel (the public one stays)");
        }
        printChannels(out);
        return;
    }
    if (equalsIgnoreCase(sub, "send") && argc >= 3) {
        joinArgs(2, argc, argv, text, sizeof(text));
        out.println(mt::sendText(0, 0, text) ? "  queued on the public channel" : "  not sent");
        return;
    }
    if (equalsIgnoreCase(sub, "chsend") && argc >= 4) {
        joinArgs(3, argc, argv, text, sizeof(text));
        out.println(mt::sendText(static_cast<uint8_t>(atoi(argv[2])), 0, text) ? "  queued" : "  not sent");
        return;
    }
    if (equalsIgnoreCase(sub, "dm") && argc >= 4) {
        const uint32_t peer = parsePeer(argv[2]);
        if (peer == 0) {
            out.println("  no such node (its name, or the first 4 bytes of its key in hex)");
            return;
        }
        joinArgs(3, argc, argv, text, sizeof(text));
        out.println(mt::sendText(0, peer, text) ? "  queued (waits for the ack)" : "  not sent");
        return;
    }
    if (equalsIgnoreCase(sub, "name") && argc >= 3) {
        joinArgs(2, argc, argv, text, sizeof(text));
        mt::setName(text);
        out.printf("  %s, advertised\r\n", mt::myName());
        return;
    }
    if (equalsIgnoreCase(sub, "advert")) {
        const bool flood = argc >= 3 && equalsIgnoreCase(argv[2], "flood");
        mt::advert(flood);
        out.println(flood ? "  advert queued (flood)" : "  advert queued (zero hop)");
        return;
    }
    if (equalsIgnoreCase(sub, "loc") && argc >= 3) {
        if (equalsIgnoreCase(argv[2], "off")) mt::setLocationMode(0);
        else if (equalsIgnoreCase(argv[2], "approx")) mt::setLocationMode(1);
        else if (equalsIgnoreCase(argv[2], "precise")) mt::setLocationMode(2);
        out.printf("  position in the advert: %s\r\n", mt::locationMode() == 0 ? "not shared"
                                                       : mt::locationMode() == 1 ? "rounded"
                                                                                 : "precise");
        return;
    }
    if (equalsIgnoreCase(sub, "power") && argc >= 3) {
        mt::setTxDbm(atoi(argv[2]));
        out.printf("  %d dBm\r\n", mt::txDbm());
        return;
    }
    if (equalsIgnoreCase(sub, "log")) {
        for (int i = 0; i < mt::logCount(); ++i) {
            const mt::LogLine& l = mt::logLine(i);
            out.printf("   %4lus ago %-11s %-7s %u hop%s %4d dBm  %s\r\n",
                       static_cast<unsigned long>((millis() - l.ms) / 1000), mc::payloadTypeName(l.type),
                       mc::routeTypeName(l.route), l.hops, l.hops == 1 ? " " : "s", l.rssi, l.text);
        }
        return;
    }
    if (equalsIgnoreCase(sub, "selftest")) {
        selfTest(out);
        return;
    }
    out.printf("  %s, %.3f MHz SF%u BW%g, %s; packets %lu (read %lu), %d nodes, not MeshCore %lu\r\n", pr.name,
               pr.freqHz / 1e6, pr.sf, pr.bwHz / 1000.0, mt::running() ? "listening" : "stopped",
               static_cast<unsigned long>(mt::packets()), static_cast<unsigned long>(mt::decoded()), mt::nodeCount(),
               static_cast<unsigned long>(mt::notMeshCore()));
    if (mt::myKey()) {
        const uint8_t* k = mt::myKey();
        out.printf("  this node: %s, key %02x%02x%02x%02x..., position %s, %d dBm\r\n", mt::myName(), k[0], k[1], k[2],
                   k[3], mt::locationMode() == 0 ? "not shared" : mt::locationMode() == 1 ? "rounded" : "precise",
                   mt::txDbm());
    }
    char counts[160] = "";
    for (uint8_t t = 0; t < 16; ++t) {
        if (mt::typeCount(t) == 0) continue;
        char one[32];
        snprintf(one, sizeof(one), "%s%s %lu", counts[0] ? ", " : "", mc::payloadTypeName(t),
                 static_cast<unsigned long>(mt::typeCount(t)));
        strlcat(counts, one, sizeof(counts));
    }
    if (counts[0]) out.printf("  traffic: %s\r\n", counts);
    printNodes(out);
    for (int i = 0; i < mt::otherCount(); ++i)
        out.printf("   channel 0x%02X (key not known): %lu packets\r\n", mt::other(i).hash,
                   static_cast<unsigned long>(mt::other(i).packets));
    for (int i = 0; i < mt::chatCount(); ++i) {
        const mt::ChatLine& c = mt::chat(i);
        char where[40];
        if (c.peer) {
            char peer[40];
            mt::peerLabel(c.peer, peer, sizeof(peer));
            snprintf(where, sizeof(where), "direct %s", peer);
        } else {
            snprintf(where, sizeof(where), "%s", c.channel < mt::channelCount() ? mt::channel(c.channel).name : "?");
        }
        out.printf("   %5s [%s] %s: %s%s%s\r\n", c.time, where, c.sender, c.text, c.mine ? "  - " : "",
                   c.mine ? stateText(c.state) : "");
    }
    out.println("  meshcore start | stop | preset [n] | send <text> | chsend <ch> <text> | dm <node> <text> | name <n> "
                "| advert [flood] | loc off|approx|precise | power <dBm> | chan [add|del] | log | selftest");
}

class MeshCoreTool : public Tool {
public:
    const char* id() const override { return "meshcore"; }
    const char* title() const override { return "MeshCore"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    void begin(CommandTable& commands) override {
        meshcoretool::g_chat.data();  // the table in PSRAM, before any other task can touch it
        meshcoretool::g_nodes.data();  // the table in PSRAM, before any other task can touch it
        meshcoretool::g_q.data();  // the table in PSRAM, before any other task can touch it
        if (!c5::available()) return;  // runs on the board that drives the C5
        commands.add({"meshcore", "[start | stop | preset | send | dm | name | advert | chan | log | selftest ...]",
                      "MeshCore: the nodes, the chat, the traffic; send to a channel or a node", cmdMeshCore, this});
    }
    void loop() override { mt::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::MeshCoreTool;
MANTIS_TOOL(MeshCoreTool)

#endif  // MANTIS_HAS_DISPLAY
