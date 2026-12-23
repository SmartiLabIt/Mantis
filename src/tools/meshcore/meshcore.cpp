// Mantis - tool "meshcore": a passive MeshCore detector and reader. See meshcore.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "meshcore.h"

#include <Arduino.h>
#include <Preferences.h>
#include <mbedtls/aes.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "core/clock.h"
#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_geo.h"
#include "mantis_loramsg.h"
#include "mantis_meshcore.h"
#include "tools/gps/gps.h"
#include "tools/link/link.h"

namespace mantis {

namespace meshcoretool {

namespace {

namespace mc = ::mantis::meshcore;

constexpr uint32_t kRestartMs = 2500;
constexpr char kPrefs[] = "meshcore";
constexpr int kTypes = 16;

bool g_running = false;
bool g_loaded = false;
int g_preset = 0;
uint32_t g_lastStartMs = 0;
uint32_t g_changes = 0;

uint32_t g_packets = 0, g_decoded = 0, g_notMc = 0;
uint32_t g_typeCount[kTypes] = {};
Node g_nodes[kMaxNodes];
int g_nodeN = 0;
int g_order[kMaxNodes];  // indexes into g_nodes, most recently heard first
bool g_orderDirty = true;
ChatLine g_chat[kMaxChat];
int g_chatN = 0, g_chatHead = 0;
Channel g_channels[kMaxChannels];
int g_channelN = 0;
char g_specs[kMaxChannels][72];  // what was typed for each added channel (kept in NVS)
LogLine g_log[kMaxLog];
int g_logN = 0, g_logHead = 0;
OtherChannel g_other[kMaxOther];
int g_otherN = 0;
::mantis::loramsg::Dedup g_dedup;  // packet ids: a packet relayed by several repeaters counts once

uint8_t bwCode(uint32_t bwHz) {
    if (bwHz >= 500000u) return 0x06;
    if (bwHz >= 250000u) return 0x05;
    if (bwHz >= 125000u) return 0x04;
    return 0x03;  // 62.5 kHz
}

void sha256(const uint8_t* in, size_t len, uint8_t out[32]) { mbedtls_sha256(in, len, out, 0); }

// Builds a channel from "#name" or "name key"; false if the text is neither.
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

void loadSettings() {
    if (g_loaded) return;
    g_loaded = true;
    setPublic();
    Preferences p;
    if (p.begin(kPrefs, false)) {
        g_preset = p.getUChar("preset", 0);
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
        p.end();
    }
    if (g_preset < 0 || g_preset >= mc::presetCount()) g_preset = 0;
}

void startRx() {
    const mc::Preset& p = mc::preset(g_preset);
    c5::loraStart(p.freqHz, p.sf, bwCode(p.bwHz), mc::kSync, mc::kPreamble);
    g_lastStartMs = millis();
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

// Checks the 2-byte MAC (HMAC-SHA256 with the key as a 32-byte secret) and decrypts (AES-128-ECB, the
// key's first 16 bytes), the way MeshCore does.
bool openGroup(const Channel& c, const mc::GroupInfo& g, uint8_t* out) {
    uint8_t secret[32] = {};
    memcpy(secret, c.key, c.keyLen);
    uint8_t mac[32];
    if (mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), secret, sizeof(secret), g.cipher, g.cipherLen,
                        mac) != 0)
        return false;
    if (memcmp(mac, g.mac, mc::kMacLen) != 0) return false;
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    int rc = mbedtls_aes_setkey_dec(&ctx, c.key, 128);
    for (size_t i = 0; rc == 0 && i < g.cipherLen; i += mc::kBlock)
        rc = mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_DECRYPT, g.cipher + i, out + i);
    mbedtls_aes_free(&ctx);
    return rc == 0;
}

void addChat(int chan, const char* sender, const char* text, size_t len, const mc::Packet& p,
             const c5::LoraPktInfo& pk) {
    ChatLine& c = g_chat[g_chatHead];
    c = ChatLine{};
    c.channel = static_cast<uint8_t>(chan);
    strlcpy(c.sender, sender, sizeof(c.sender));
    const size_t k = len < sizeof(c.text) - 1 ? len : sizeof(c.text) - 1;
    memcpy(c.text, text, k);
    c.text[k] = '\0';
    for (size_t i = 0; i < k; ++i)
        if (static_cast<uint8_t>(c.text[i]) < 0x20) c.text[i] = ' ';
    struct tm t;
    if (clock::local(t)) snprintf(c.time, sizeof(c.time), "%02d:%02d", t.tm_hour, t.tm_min);
    c.rssi = pk.rssi;
    c.hops = p.flood() ? p.hopCount : 0;
    g_chatHead = (g_chatHead + 1) % kMaxChat;
    if (g_chatN < kMaxChat) ++g_chatN;
}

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
            addChat(i, sender, body, bodyLen, p, pk);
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

void onPacket(const c5::LoraPktInfo& pk, const uint8_t* payload, uint8_t len) {
    if (!g_running || !pk.crcOk) return;
    mc::Packet p;
    if (!mc::parsePacket(payload, len, p) || p.version() != 0) {
        ++g_notMc;
        ++g_changes;
        return;
    }
    if (g_dedup.seen(mc::packetId(p), 0)) return;  // the same packet relayed again
    ++g_packets;
    ++g_typeCount[p.payloadType()];
    ++g_changes;
    char line[56], a[34], b[34];
    switch (p.payloadType()) {
    case mc::Advert:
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
        hashLabel(&ad.src, 1, a, sizeof(a));
        hashLabel(&ad.dest, 1, b, sizeof(b));
        snprintf(line, sizeof(line), "%s > %s, %u bytes", a, b, static_cast<unsigned>(ad.cipherLen));
        addLog(p, pk, line);
        break;
    }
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

void start() {
    loadSettings();
    if (!c5::available()) return;
    c5::setLoraPacketSink(&onPacket);
    g_running = true;
    startRx();
}

void stop() {
    if (!g_running) return;
    g_running = false;
    c5::setLoraPacketSink(nullptr);
    c5::loraStop();
}

void poll() {
    if (!g_running) return;
    const uint32_t now = millis();
    if (now - g_lastStartMs > kRestartMs && (c5::loraStatusMs() == 0 || now - c5::loraStatusMs() > kRestartMs))
        startRx();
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
    if (g_running) startRx();
    ++g_changes;
}

const char* presetName() {
    loadSettings();
    return mc::preset(g_preset).name;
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

void nodeLabel(const Node& n, char* out, unsigned size) {
    if (n.name[0]) {
        snprintf(out, size, "%s", n.name);
        return;
    }
    char hx[9];
    hex(n.pubKey, 4, hx);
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

// The crypto MeshCore uses, against published vectors, and a whole group message from an independent
// implementation (.NET AES-ECB, MAC checked with Python's hmac).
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
        if (n.pathN) {
            char line[96] = "     via";
            for (int k = 0; k < n.pathN; ++k) {
                char hx[8];
                for (int b = 0; b < n.hashSize; ++b) snprintf(hx + 2 * b, 3, "%02x", n.path[k * n.hashSize + b]);
                strlcat(line, k ? ", " : " ", sizeof(line));
                strlcat(line, hx, sizeof(line));
            }
            out.printf("%s\r\n", line);
        }
    }
}

void printChannels(Output& out) {
    for (int i = 0; i < mt::channelCount(); ++i) {
        const mt::Channel& c = mt::channel(i);
        out.printf("   %d %-16s hash 0x%02X, %u-byte key, %lu message%s\r\n", i, c.name, c.hash, c.keyLen,
                   static_cast<unsigned long>(c.messages), c.messages == 1 ? "" : "s");
    }
}

void cmdMeshCore(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc >= 2 ? argv[1] : "";
    const mc::Preset& pr = mc::preset(mt::presetIdx());
    if (equalsIgnoreCase(sub, "start")) {
        mt::start();
        out.printf("  listening: %s, %.3f MHz SF%u BW%g\r\n", pr.name, pr.freqHz / 1e6, pr.sf, pr.bwHz / 1000.0);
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
            char spec[72] = "";
            for (int i = 3; i < argc; ++i) {
                if (i > 3) strlcat(spec, " ", sizeof(spec));
                strlcat(spec, argv[i], sizeof(spec));
            }
            out.println(mt::addChannel(spec) ? "  added"
                                             : "  not added: use #name, or name and a 16/32-byte key in hex or base64 "
                                               "(at most 4, no duplicates)");
        } else if (argc >= 4 && equalsIgnoreCase(argv[2], "del")) {
            out.println(mt::removeChannel(atoi(argv[3])) ? "  removed" : "  no such channel (the public one stays)");
        }
        printChannels(out);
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
        const char* ch = c.channel < mt::channelCount() ? mt::channel(c.channel).name : "?";
        out.printf("   %5s [%s] %s: %s\r\n", c.time, ch, c.sender, c.text);
    }
    out.println("  meshcore start | stop | preset [name|1-4] | chan [add <#name | name key> | del <n>] | log | "
                "selftest");
}

class MeshCoreTool : public Tool {
public:
    const char* id() const override { return "meshcore"; }
    const char* title() const override { return "MeshCore"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    void begin(CommandTable& commands) override {
        if (!c5::available()) return;  // runs on the board that drives the C5
        commands.add({"meshcore", "[start | stop | preset [n] | chan [add|del] | log | selftest]",
                      "MeshCore: list the nodes heard, read the public and known channels (passive)", cmdMeshCore,
                      this});
    }
    void loop() override { mt::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::MeshCoreTool;
MANTIS_TOOL(MeshCoreTool)
