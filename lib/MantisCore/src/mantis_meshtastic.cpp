// Mantis - reading Meshtastic LoRa packets. See mantis_meshtastic.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_meshtastic.h"

#include <string.h>

namespace mantis::mesh {

namespace {

// The modem presets of the Meshtastic firmware (bandwidth, SF, coding rate), LongFast first.
const Preset kPresets[] = {
    {"LongFast", 250000u, 11, 5},     {"LongSlow", 125000u, 12, 8},  {"LongModerate", 125000u, 11, 8},
    {"MediumSlow", 250000u, 10, 5},   {"MediumFast", 250000u, 9, 5}, {"ShortSlow", 250000u, 8, 5},
    {"ShortFast", 250000u, 7, 5},     {"ShortTurbo", 500000u, 7, 5},
};
constexpr int kPresetN = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

uint32_t get32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

void put32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}

void copyString(const uint8_t* d, size_t len, char* out, size_t cap) {
    const size_t n = len < cap - 1 ? len : cap - 1;
    memcpy(out, d, n);
    out[n] = '\0';
    for (size_t i = 0; i < n; ++i)  // printable: control characters become spaces
        if (static_cast<uint8_t>(out[i]) < 0x20) out[i] = ' ';
}

float asFloat(uint64_t v) {
    const uint32_t u = static_cast<uint32_t>(v);
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

}  // namespace

int presetCount() { return kPresetN; }
const Preset& preset(int i) { return kPresets[(i >= 0 && i < kPresetN) ? i : 0]; }

uint32_t djb2(const char* s) {
    uint32_t h = 5381;
    for (const char* c = s ? s : ""; *c; ++c) h = ((h << 5) + h) + static_cast<uint8_t>(*c);
    return h;
}

uint32_t frequencyHz(const char* channelName, uint32_t bwHz, uint32_t startHz, uint32_t endHz) {
    if (bwHz == 0 || endHz <= startHz) return 0;
    const uint32_t slots = (endHz - startHz) / bwHz;
    if (slots == 0) return 0;
    const uint32_t slot = djb2(channelName) % slots;
    return startHz + bwHz / 2 + slot * bwHz;
}

bool parseHeader(const uint8_t* in, size_t len, Header& h) {
    if (in == nullptr || len < kHeaderLen) return false;
    h.dest = get32(in);
    h.from = get32(in + 4);
    h.id = get32(in + 8);
    h.flags = in[12];
    h.channel = in[13];
    h.nextHop = in[14];
    h.relayNode = in[15];
    return true;
}

void defaultKey(uint8_t key[16]) {
    static const uint8_t k[16] = {0xd4, 0xf1, 0xbb, 0x3a, 0x20, 0x29, 0x07, 0x59,
                                  0xf0, 0xbc, 0xff, 0xab, 0xcf, 0x4e, 0x69, 0x01};
    memcpy(key, k, 16);
}

uint8_t channelHash(const char* name, const uint8_t* key, size_t keyLen) {
    uint8_t h = 0;
    for (const char* c = name ? name : ""; *c; ++c) h ^= static_cast<uint8_t>(*c);
    for (size_t i = 0; i < keyLen; ++i) h ^= key[i];
    return h;
}

void nonceFor(uint32_t packetId, uint32_t from, uint8_t nonce[16]) {
    memset(nonce, 0, 16);
    put32(nonce, packetId);  // the 64-bit packet id, upper half zero
    put32(nonce + 8, from);
}

// ---- protobuf ----

bool PbReader::varint(uint64_t& v) {
    v = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        if (p_ >= end_) return false;
        const uint8_t b = *p_++;
        v |= static_cast<uint64_t>(b & 0x7F) << shift;
        if (!(b & 0x80)) return true;
    }
    return false;
}

bool PbReader::next(uint32_t& field, uint8_t& wireType, uint64_t& value, const uint8_t*& data, size_t& len) {
    if (!ok_ || p_ >= end_) return false;
    uint64_t key;
    if (!varint(key)) return ok_ = false;
    field = static_cast<uint32_t>(key >> 3);
    wireType = static_cast<uint8_t>(key & 7);
    value = 0;
    data = nullptr;
    len = 0;
    switch (wireType) {
    case 0:
        if (!varint(value)) return ok_ = false;
        return true;
    case 1:
        if (end_ - p_ < 8) return ok_ = false;
        for (int i = 7; i >= 0; --i) value = (value << 8) | p_[i];
        p_ += 8;
        return true;
    case 2: {
        uint64_t l;
        if (!varint(l) || l > static_cast<uint64_t>(end_ - p_)) return ok_ = false;
        data = p_;
        len = static_cast<size_t>(l);
        p_ += l;
        return true;
    }
    case 5:
        if (end_ - p_ < 4) return ok_ = false;
        value = get32(p_);
        p_ += 4;
        return true;
    default:
        return ok_ = false;  // groups (3, 4) are not used by Meshtastic
    }
}

bool parseData(const uint8_t* in, size_t len, Data& d) {
    d = Data{};
    PbReader r(in, len);
    uint32_t f;
    uint8_t wt;
    uint64_t v;
    const uint8_t* p;
    size_t n;
    bool havePort = false;
    while (r.next(f, wt, v, p, n)) {
        if (f == 1 && wt == 0) {
            d.portnum = static_cast<uint32_t>(v);
            havePort = true;
        } else if (f == 2 && wt == 2) {
            d.payload = p;
            d.payloadLen = n;
        } else if (f == 3 && wt == 0) {
            d.wantResponse = v != 0;
        } else if (f == 6 && wt == 5) {
            d.requestId = static_cast<uint32_t>(v);
        }
    }
    return r.ok() && havePort;
}

bool parseUser(const uint8_t* in, size_t len, User& u) {
    u = User{};
    PbReader r(in, len);
    uint32_t f;
    uint8_t wt;
    uint64_t v;
    const uint8_t* p;
    size_t n;
    while (r.next(f, wt, v, p, n)) {
        if (f == 1 && wt == 2) copyString(p, n, u.id, sizeof(u.id));
        else if (f == 2 && wt == 2) copyString(p, n, u.longName, sizeof(u.longName));
        else if (f == 3 && wt == 2) copyString(p, n, u.shortName, sizeof(u.shortName));
        else if (f == 5 && wt == 0) u.hwModel = static_cast<uint32_t>(v);
        else if (f == 7 && wt == 0) u.role = static_cast<uint32_t>(v);
        else if (f == 8 && wt == 2) {
            u.hasPublicKey = n == 32;
            if (u.hasPublicKey) memcpy(u.publicKey, p, 32);
        }
    }
    return r.ok() && (u.longName[0] || u.shortName[0] || u.id[0]);
}

bool parsePosition(const uint8_t* in, size_t len, Position& pos) {
    pos = Position{};
    PbReader r(in, len);
    uint32_t f;
    uint8_t wt;
    uint64_t v;
    const uint8_t* p;
    size_t n;
    bool lat = false, lon = false;
    while (r.next(f, wt, v, p, n)) {
        if (f == 1 && wt == 5) {
            pos.latI = static_cast<int32_t>(static_cast<uint32_t>(v));
            lat = true;
        } else if (f == 2 && wt == 5) {
            pos.lonI = static_cast<int32_t>(static_cast<uint32_t>(v));
            lon = true;
        } else if (f == 3 && wt == 0) {
            pos.altitude = static_cast<int32_t>(static_cast<uint32_t>(v));
            pos.hasAlt = true;
        } else if (f == 4 && wt == 5) {
            pos.time = static_cast<uint32_t>(v);
        } else if (f == 19 && wt == 0) {
            pos.satsInView = static_cast<uint32_t>(v);
        } else if (f == 23 && wt == 0) {
            pos.precisionBits = static_cast<uint32_t>(v);
        }
    }
    pos.hasLatLon = lat && lon && !(pos.latI == 0 && pos.lonI == 0) && pos.latI >= -900000000 &&
                    pos.latI <= 900000000 && pos.lonI >= -1800000000 && pos.lonI <= 1800000000;
    return r.ok();
}

bool parseTelemetry(const uint8_t* in, size_t len, DeviceMetrics& m) {
    m = DeviceMetrics{};
    PbReader r(in, len);
    uint32_t f;
    uint8_t wt;
    uint64_t v;
    const uint8_t* p;
    size_t n;
    while (r.next(f, wt, v, p, n)) {
        if (f != 2 || wt != 2) continue;  // only the device-metrics variant
        m.has = true;
        PbReader d(p, n);
        uint32_t f2;
        uint8_t wt2;
        uint64_t v2;
        const uint8_t* p2;
        size_t n2;
        while (d.next(f2, wt2, v2, p2, n2)) {
            if (f2 == 1 && wt2 == 0) m.battery = static_cast<uint32_t>(v2);
            else if (f2 == 2 && wt2 == 5) m.voltage = asFloat(v2);
            else if (f2 == 3 && wt2 == 5) m.channelUtil = asFloat(v2);
            else if (f2 == 4 && wt2 == 5) m.airUtilTx = asFloat(v2);
            else if (f2 == 5 && wt2 == 0) m.uptime = static_cast<uint32_t>(v2);
        }
        if (!d.ok()) return false;
    }
    return r.ok();
}

const char* portName(uint32_t port) {
    switch (port) {
    case 1: return "text";
    case 3: return "position";
    case 4: return "node info";
    case 5: return "routing";
    case 6: return "admin";
    case 8: return "waypoint";
    case 32: return "reply";
    case 34: return "paxcounter";
    case 65: return "store & forward";
    case 66: return "range test";
    case 67: return "telemetry";
    case 70: return "traceroute";
    case 71: return "neighbours";
    case 73: return "map report";
    default: return "other";
    }
}

const char* roleName(uint32_t role) {
    switch (role) {
    case 0: return "client";
    case 1: return "client mute";
    case 2: return "router";
    case 4: return "repeater";
    case 5: return "tracker";
    case 6: return "sensor";
    case 11: return "router late";
    default: return "";
    }
}

const char* hwModelName(uint32_t hw) {
    switch (hw) {
    case 4: return "T-Beam";
    case 7: return "T-Echo";
    case 9: return "RAK4631";
    case 43: return "Heltec V3";
    case 44: return "Heltec WSL V3";
    case 50: return "T-Deck";
    default: return "";
    }
}

// ---- sending -----------------------------------------------------------------------------------

uint8_t makeFlags(uint8_t hopLimit, bool wantAck, uint8_t hopStart) {
    return static_cast<uint8_t>((hopLimit & 0x07) | (wantAck ? 0x08 : 0) | ((hopStart & 0x07) << 5));
}

void writeHeader(const Header& h, uint8_t out[16]) {
    put32(out, h.dest);
    put32(out + 4, h.from);
    put32(out + 8, h.id);
    out[12] = h.flags;
    out[13] = h.channel;
    out[14] = h.nextHop;
    out[15] = h.relayNode;
}

void PbWriter::raw(uint8_t b) {
    if (n_ >= cap_) {
        ok_ = false;
        return;
    }
    buf_[n_++] = b;
}

void PbWriter::rawVarint(uint64_t v) {
    do {
        uint8_t b = static_cast<uint8_t>(v & 0x7F);
        v >>= 7;
        if (v) b |= 0x80;
        raw(b);
    } while (v);
}

void PbWriter::varint(uint32_t field, uint64_t v) {
    rawVarint(static_cast<uint64_t>(field) << 3 | 0);
    rawVarint(v);
}

void PbWriter::fixed32(uint32_t field, uint32_t v) {
    rawVarint(static_cast<uint64_t>(field) << 3 | 5);
    for (int i = 0; i < 4; ++i) raw(static_cast<uint8_t>(v >> (8 * i)));
}

void PbWriter::bytes(uint32_t field, const uint8_t* d, size_t n) {
    rawVarint(static_cast<uint64_t>(field) << 3 | 2);
    rawVarint(n);
    for (size_t i = 0; i < n; ++i) raw(d[i]);
}

void PbWriter::string(uint32_t field, const char* s) {
    bytes(field, reinterpret_cast<const uint8_t*>(s), s ? strlen(s) : 0);
}

size_t encodeData(const DataOut& d, uint8_t* out, size_t cap) {
    PbWriter w(out, cap);
    w.varint(1, d.portnum);
    if (d.payloadLen) w.bytes(2, d.payload, d.payloadLen);
    if (d.wantResponse) w.varint(3, 1);
    if (d.requestId) w.fixed32(6, d.requestId);
    if (d.wantResponse) w.varint(9, 2);  // bitfield: bit 1 mirrors want_response
    return w.ok() ? w.length() : 0;
}

size_t encodeUser(uint32_t nodeNum, const char* longName, const char* shortName, uint32_t hwModel, uint32_t role,
                  const uint8_t* publicKey, uint8_t* out, size_t cap) {
    char id[12];
    static const char hex[] = "0123456789abcdef";
    id[0] = '!';
    for (int i = 0; i < 8; ++i) id[1 + i] = hex[(nodeNum >> (28 - 4 * i)) & 15];
    id[9] = '\0';
    PbWriter w(out, cap);
    w.string(1, id);
    w.string(2, longName);
    w.string(3, shortName);
    w.varint(5, hwModel);
    if (role) w.varint(7, role);
    if (publicKey) w.bytes(8, publicKey, 32);
    return w.ok() ? w.length() : 0;
}

int32_t reducePrecision(int32_t v, uint32_t bits) {
    if (bits == 0 || bits >= 32) return v;
    uint32_t u = static_cast<uint32_t>(v) & (0xFFFFFFFFu << (32 - bits));
    u += 1u << (31 - bits);
    return static_cast<int32_t>(u);
}

size_t encodePosition(int32_t latI, int32_t lonI, int32_t altitude, uint32_t time, uint32_t precisionBits,
                      uint8_t* out, size_t cap) {
    PbWriter w(out, cap);
    w.sfixed32(1, latI);
    w.sfixed32(2, lonI);
    if (altitude) w.varint(3, static_cast<uint64_t>(static_cast<int64_t>(altitude)));
    if (time) w.fixed32(4, time);
    w.varint(5, 2);  // location source: internal (the device's own GPS)
    if (precisionBits) w.varint(23, precisionBits);
    return w.ok() ? w.length() : 0;
}

size_t encodeRouting(uint32_t errorReason, const uint8_t* proof, size_t proofLen, uint8_t* out, size_t cap) {
    PbWriter w(out, cap);
    w.varint(3, errorReason);  // a oneof member: written even when NONE (0)
    if (proof && proofLen) w.bytes(4, proof, proofLen);
    return w.ok() ? w.length() : 0;
}

bool parseRouting(const uint8_t* in, size_t len, uint32_t& errorReason) {
    errorReason = 0;
    PbReader r(in, len);
    uint32_t f;
    uint8_t wt;
    uint64_t v;
    const uint8_t* p;
    size_t n;
    bool have = false;
    while (r.next(f, wt, v, p, n)) {
        if (f == 3 && wt == 0) {
            errorReason = static_cast<uint32_t>(v);
            have = true;
        }
    }
    return r.ok() && have;
}

void ccmNonce(uint32_t packetId, uint32_t from, uint32_t extraNonce, uint8_t nonce[13]) {
    memset(nonce, 0, 13);
    put32(nonce, packetId);
    put32(nonce + 4, extraNonce);
    put32(nonce + 8, from);
}

size_t ackProofInput(uint32_t from, uint32_t to, uint32_t requestId, const uint8_t* routing, size_t routingLen,
                     uint8_t* out, size_t cap) {
    const size_t n = 3 + 12 + routingLen;
    if (n > cap) return 0;
    memcpy(out, "ack", 3);
    put32(out + 3, from);
    put32(out + 7, to);
    put32(out + 11, requestId);
    if (routingLen) memcpy(out + 15, routing, routingLen);
    return n;
}

size_t expandPsk(const uint8_t* psk, size_t pskLen, uint8_t key[32]) {
    memset(key, 0, 32);
    if (psk == nullptr || pskLen == 0) return 0;
    if (pskLen == 1) {
        if (psk[0] == 0) return 0;
        defaultKey(key);
        key[15] = static_cast<uint8_t>(key[15] + psk[0] - 1);
        return 16;
    }
    const size_t n = pskLen > 32 ? 32 : pskLen;
    memcpy(key, psk, n);
    return n <= 16 ? 16 : 32;
}

size_t decodePsk(const char* text, uint8_t out[32]) {
    if (text == nullptr) return 0;
    const size_t n = strlen(text);
    if (n == 0) return 0;
    auto hexv = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    bool hex = n % 2 == 0 && n <= 64 && (n == 2 || n == 32 || n == 64);
    for (size_t i = 0; hex && i < n; ++i) hex = hexv(text[i]) >= 0;
    if (hex) {
        for (size_t i = 0; i < n / 2; ++i) out[i] = static_cast<uint8_t>(hexv(text[2 * i]) << 4 | hexv(text[2 * i + 1]));
        return n / 2;
    }
    auto b64 = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+' || c == '-') return 62;
        if (c == '/' || c == '_') return 63;
        return -1;
    };
    uint32_t acc = 0;
    int bits = 0;
    size_t k = 0;
    for (size_t i = 0; i < n; ++i) {
        if (text[i] == '=') {
            for (size_t j = i; j < n; ++j)
                if (text[j] != '=') return 0;
            break;
        }
        const int v = b64(text[i]);
        if (v < 0) return 0;
        acc = (acc << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (k >= 32) return 0;
            out[k++] = static_cast<uint8_t>(acc >> bits);
        }
    }
    return k;
}

uint8_t hopLimitForResponse(uint8_t hopStart, uint8_t hopLimit, uint8_t configured) {
    if (hopStart == 0 || hopLimit > hopStart) return configured;  // hops unknown (older firmware)
    const int used = hopStart - hopLimit;
    if (used > configured) return static_cast<uint8_t>(used);
    if (used + 2 < configured) return static_cast<uint8_t>(used + 2);
    return configured;
}

}  // namespace mantis::mesh
