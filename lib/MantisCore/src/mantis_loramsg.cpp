// Mantis - the LoRa Messaging frame. See mantis_loramsg.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_loramsg.h"

#include <string.h>

namespace mantis::loramsg {

namespace {

void put32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}

uint32_t get32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

uint8_t channelId(const char* name) {
    uint32_t h = 2166136261u;
    for (const char* c = name ? name : ""; *c; ++c) {
        h ^= static_cast<uint8_t>(*c);
        h *= 16777619u;
    }
    return static_cast<uint8_t>(h ^ (h >> 8) ^ (h >> 16) ^ (h >> 24));
}

size_t packHeader(const Header& h, uint8_t* out) {
    out[0] = kMagic0;
    out[1] = kMagic1;
    out[2] = kVersion;
    out[3] = h.type;
    out[4] = h.chan;
    put32(out + 5, h.src);
    put32(out + 9, h.nonce);
    return kHeaderLen;
}

bool parseHeader(const uint8_t* in, size_t len, Header& h) {
    if (in == nullptr || len < kHeaderLen + kTagLen) return false;
    if (in[0] != kMagic0 || in[1] != kMagic1 || in[2] != kVersion) return false;
    h.type = in[3];
    h.chan = in[4];
    h.src = get32(in + 5);
    h.nonce = get32(in + 9);
    return true;
}

void ivFor(const Header& h, uint8_t iv[12]) {
    put32(iv, h.src);
    put32(iv + 4, h.nonce);
    iv[8] = h.type;
    iv[9] = h.chan;
    iv[10] = 0;
    iv[11] = 0;
}

size_t packText(const char* name, const char* text, uint8_t* out, size_t cap) {
    const size_t nl = name ? strlen(name) : 0;
    const size_t tl = text ? strlen(text) : 0;
    if (nl > kMaxName || tl == 0 || tl > kMaxText || 1 + nl + tl > cap) return 0;
    out[0] = static_cast<uint8_t>(nl);
    if (nl) memcpy(out + 1, name, nl);
    memcpy(out + 1 + nl, text, tl);
    return 1 + nl + tl;
}

bool parseText(const uint8_t* in, size_t len, char* name, size_t nameCap, char* text, size_t textCap) {
    if (in == nullptr || len < 2) return false;
    const size_t nl = in[0];
    if (nl > kMaxName || 1 + nl >= len) return false;  // a name and at least one character of text
    const size_t tl = len - 1 - nl;
    if (tl > kMaxText || nl >= nameCap || tl >= textCap) return false;
    memcpy(name, in + 1, nl);
    name[nl] = '\0';
    memcpy(text, in + 1 + nl, tl);
    text[tl] = '\0';
    for (size_t i = 0; i < tl; ++i)  // keep it printable: control characters become spaces
        if (static_cast<uint8_t>(text[i]) < 0x20) text[i] = ' ';
    for (size_t i = 0; i < nl; ++i)
        if (static_cast<uint8_t>(name[i]) < 0x20) name[i] = ' ';
    return true;
}

size_t packAck(uint32_t src, uint32_t nonce, uint8_t* out) {
    put32(out, src);
    put32(out + 4, nonce);
    return 8;
}

bool parseAck(const uint8_t* in, size_t len, uint32_t& src, uint32_t& nonce) {
    if (in == nullptr || len != 8) return false;
    src = get32(in);
    nonce = get32(in + 4);
    return true;
}

size_t packPing(uint16_t seq, uint8_t* out) {
    out[0] = static_cast<uint8_t>(seq);
    out[1] = static_cast<uint8_t>(seq >> 8);
    return 2;
}

bool parsePing(const uint8_t* in, size_t len, uint16_t& seq) {
    if (in == nullptr || len != 2) return false;
    seq = static_cast<uint16_t>(in[0] | (in[1] << 8));
    return true;
}

size_t packPong(const PongInfo& p, uint8_t* out) {
    put32(out, p.src);
    put32(out + 4, p.nonce);
    out[8] = static_cast<uint8_t>(p.seq);
    out[9] = static_cast<uint8_t>(p.seq >> 8);
    out[10] = static_cast<uint8_t>(p.rssi);
    out[11] = static_cast<uint8_t>(p.snr);
    if (!p.hasPos) return 12;
    put32(out + 12, static_cast<uint32_t>(p.latE7));
    put32(out + 16, static_cast<uint32_t>(p.lonE7));
    return 20;
}

bool parsePong(const uint8_t* in, size_t len, PongInfo& p) {
    if (in == nullptr || (len != 12 && len != 20)) return false;
    p.src = get32(in);
    p.nonce = get32(in + 4);
    p.seq = static_cast<uint16_t>(in[8] | (in[9] << 8));
    p.rssi = static_cast<int8_t>(in[10]);
    p.snr = static_cast<int8_t>(in[11]);
    p.hasPos = len == 20;
    p.latE7 = p.hasPos ? static_cast<int32_t>(get32(in + 12)) : 0;
    p.lonE7 = p.hasPos ? static_cast<int32_t>(get32(in + 16)) : 0;
    if (p.hasPos && (p.latE7 < -900000000 || p.latE7 > 900000000 || p.lonE7 < -1800000000 || p.lonE7 > 1800000000))
        return false;  // not a position
    return true;
}

size_t packBeacon(const BeaconInfo& b, uint8_t* out) {
    out[0] = static_cast<uint8_t>(b.seq);
    out[1] = static_cast<uint8_t>(b.seq >> 8);
    out[2] = static_cast<uint8_t>(b.intervalS);
    out[3] = static_cast<uint8_t>(b.intervalS >> 8);
    out[4] = static_cast<uint8_t>(b.dbm);
    out[5] = b.sf;
    out[6] = b.hasPos ? 1 : 0;
    size_t k = 7;
    if (b.hasPos) {
        put32(out + k, static_cast<uint32_t>(b.latE7));
        put32(out + k + 4, static_cast<uint32_t>(b.lonE7));
        k += 8;
    }
    size_t n = strlen(b.name);
    if (n > kMaxName) n = kMaxName;
    out[k++] = static_cast<uint8_t>(n);
    memcpy(out + k, b.name, n);
    return k + n;
}

bool parseBeacon(const uint8_t* in, size_t len, BeaconInfo& b) {
    b = BeaconInfo{};
    if (in == nullptr || len < 8) return false;
    b.seq = static_cast<uint16_t>(in[0] | (in[1] << 8));
    b.intervalS = static_cast<uint16_t>(in[2] | (in[3] << 8));
    b.dbm = static_cast<int8_t>(in[4]);
    b.sf = in[5];
    b.hasPos = (in[6] & 1) != 0;
    size_t k = 7;
    if (b.hasPos) {
        if (len < k + 9) return false;
        b.latE7 = static_cast<int32_t>(get32(in + k));
        b.lonE7 = static_cast<int32_t>(get32(in + k + 4));
        if (b.latE7 < -900000000 || b.latE7 > 900000000 || b.lonE7 < -1800000000 || b.lonE7 > 1800000000)
            return false;  // not a position
        k += 8;
    }
    const size_t n = in[k++];
    if (n > kMaxName || k + n != len) return false;
    memcpy(b.name, in + k, n);
    b.name[n] = '\0';
    return true;
}

bool Dedup::seen(uint32_t src, uint32_t nonce) {
    for (int i = 0; i < kSize; ++i)
        if (used_[i] && src_[i] == src && nonce_[i] == nonce) return true;
    src_[head_] = src;
    nonce_[head_] = nonce;
    used_[head_] = true;
    head_ = (head_ + 1) % kSize;
    return false;
}

void Dedup::clear() {
    for (int i = 0; i < kSize; ++i) used_[i] = false;
    head_ = 0;
}

}  // namespace mantis::loramsg
