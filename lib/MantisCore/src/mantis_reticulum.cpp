// Mantis - Reticulum over LoRa: KISS, the RNode framing, packets and announces. See mantis_reticulum.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_reticulum.h"

#include <string.h>

namespace mantis::reticulum {

// ---- KISS ----------------------------------------------------------------------------------------------

size_t kissEncode(uint8_t cmd, const uint8_t* data, size_t len, uint8_t* out, size_t cap) {
    size_t n = 0;
    auto put = [&](uint8_t b) {
        if (n < cap) out[n] = b;
        ++n;
    };
    put(kFend);
    put(cmd);
    for (size_t i = 0; i < len; ++i) {
        if (data[i] == kFend) {
            put(kFesc);
            put(kTfend);
        } else if (data[i] == kFesc) {
            put(kFesc);
            put(kTfesc);
        } else {
            put(data[i]);
        }
    }
    put(kFend);
    return n <= cap ? n : 0;
}

void KissDecoder::reset() {
    len_ = 0;
    cmd_ = 0;
    inFrame_ = false;
    haveCmd_ = false;
    escape_ = false;
    outside_ = false;
}

bool KissDecoder::feed(uint8_t b) {
    outside_ = false;
    if (b == kFend) {
        const bool done = inFrame_ && haveCmd_;
        inFrame_ = true;  // a FEND ends one frame and opens the next
        haveCmd_ = false;
        escape_ = false;
        return done;  // command() and data() stay valid until the next byte
    }
    if (!inFrame_) {
        outside_ = true;
        return false;
    }
    if (escape_) {
        escape_ = false;
        if (b == kTfend) b = kFend;
        else if (b == kTfesc) b = kFesc;
    } else if (b == kFesc) {
        escape_ = true;
        return false;
    }
    if (!haveCmd_) {
        cmd_ = b;
        haveCmd_ = true;
        len_ = 0;
        return false;
    }
    if (len_ < sizeof(buf_)) buf_[len_++] = b;
    else inFrame_ = false;  // too long for any RNode command: drop it, wait for the next FEND
    return false;
}

uint32_t be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | p[3];
}

uint8_t sx126xBwCode(uint32_t bw) {
    if (bw <= 7800u) return 0x00;
    if (bw <= 10400u) return 0x08;
    if (bw <= 15600u) return 0x01;
    if (bw <= 20800u) return 0x09;
    if (bw <= 31250u) return 0x02;
    if (bw <= 41700u) return 0x0A;
    if (bw <= 62500u) return 0x03;
    if (bw <= 125000u) return 0x04;
    if (bw <= 250000u) return 0x05;
    return 0x06;
}

uint32_t sx126xBwHz(uint8_t code) {
    switch (code) {
    case 0x00: return 7800u;
    case 0x08: return 10400u;
    case 0x01: return 15600u;
    case 0x09: return 20800u;
    case 0x02: return 31250u;
    case 0x0A: return 41700u;
    case 0x03: return 62500u;
    case 0x04: return 125000u;
    case 0x05: return 250000u;
    case 0x06: return 500000u;
    default: return 0;
    }
}

uint32_t bitrate(uint8_t sf, uint32_t bwHz, uint8_t cr) {
    if (sf < 5 || sf > 12 || cr < 5 || cr > 8) return 0;
    // sf * (4 / cr) / (2^sf / (bw / 1000)) * 1000, as the firmware computes it
    return static_cast<uint32_t>(static_cast<double>(sf) * (4.0 / cr) /
                                 (static_cast<double>(1u << sf) / (bwHz / 1000.0)) * 1000.0);
}

uint16_t preambleSymbols(uint8_t sf, uint32_t bwHz, uint8_t cr) {
    if (sf < 5 || sf > 12 || bwHz == 0) return 18;
    const double targetMs = bitrate(sf, bwHz, cr) > 30000u ? 6.0 : 24.0;
    const double symbolMs = 1000.0 / (static_cast<double>(bwHz) / (1u << sf));
    double n = targetMs / symbolMs;
    if (n < 18.0) return 18;
    const uint16_t whole = static_cast<uint16_t>(n);
    return n > whole ? whole + 1 : whole;
}

bool lowDataRate(uint8_t sf, uint32_t bwHz) {
    if (bwHz == 0 || sf > 12) return false;
    return static_cast<long>((1u << sf) / (bwHz / 1000.0)) > 16;
}

// ---- RNode on the air --------------------------------------------------------------------------------

size_t partLen(size_t len, int i) {
    if (!split(len)) return i == 0 ? len : 0;
    return i == 0 ? kLoraMax - 1 : len - (kLoraMax - 1);
}

bool Reassembler::feed(const uint8_t* frame, size_t len) {
    if (frame == nullptr || len < 2) return false;
    const uint8_t header = frame[0];
    const int seq = header >> 4;
    const uint8_t* part = frame + 1;
    const size_t n = len - 1;
    if (!(header & kFlagSplit)) {  // a whole packet: drops any first half held
        seq_ = -1;
        memcpy(buf_, part, n);
        len_ = n;
        return true;
    }
    if (seq_ == seq) {  // the second half
        seq_ = -1;
        if (len_ + n > sizeof(buf_)) return false;
        memcpy(buf_ + len_, part, n);
        len_ += n;
        return true;
    }
    seq_ = seq;  // the first half (or a new one with another sequence)
    memcpy(buf_, part, n);
    len_ = n;
    return false;
}

// ---- Reticulum packets ------------------------------------------------------------------------------

bool parsePacket(const uint8_t* in, size_t len, Packet& p) {
    p = Packet{};
    if (in == nullptr || len < 2) return false;
    p.flags = in[0];
    p.hops = in[1];
    if (p.ifac()) return false;  // masked with an interface access code: nothing more is readable
    size_t at = 2;
    if (p.headerType() == 1) {
        if (len < at + kHashLen) return false;
        p.transportId = in + at;
        at += kHashLen;
    }
    if (len < at + kHashLen + 1) return false;
    p.destination = in + at;
    at += kHashLen;
    p.context = in[at++];
    p.data = in + at;
    p.dataLen = len - at;
    return true;
}

namespace {
constexpr size_t kKeyLen = 64, kNameLen = 10, kRandLen = 10, kRatchetLen = 32, kSigLen = 64;
}

bool parseAnnounce(const Packet& p, AnnounceInfo& a) {
    a = AnnounceInfo{};
    if (p.packetType() != Announce || p.data == nullptr) return false;
    const size_t ratchet = p.contextFlag() ? kRatchetLen : 0;
    const size_t fixed = kKeyLen + kNameLen + kRandLen + ratchet + kSigLen;
    if (p.dataLen < fixed) return false;
    const uint8_t* d = p.data;
    a.publicKey = d;
    a.nameHash = d + kKeyLen;
    a.randomHash = a.nameHash + kNameLen;
    a.ratchet = ratchet ? a.randomHash + kRandLen : nullptr;
    a.signature = a.randomHash + kRandLen + ratchet;
    a.appData = a.signature + kSigLen;
    a.appDataLen = p.dataLen - fixed;
    return true;
}

size_t signedData(const Packet& p, const AnnounceInfo& a, uint8_t* out, size_t cap) {
    const size_t ratchet = a.ratchet ? kRatchetLen : 0;
    const size_t n = kHashLen + kKeyLen + kNameLen + kRandLen + ratchet + a.appDataLen;
    if (n > cap || p.destination == nullptr || a.publicKey == nullptr) return 0;
    size_t at = 0;
    memcpy(out + at, p.destination, kHashLen);
    at += kHashLen;
    memcpy(out + at, a.publicKey, kKeyLen);
    at += kKeyLen;
    memcpy(out + at, a.nameHash, kNameLen);
    at += kNameLen;
    memcpy(out + at, a.randomHash, kRandLen);
    at += kRandLen;
    if (ratchet) {
        memcpy(out + at, a.ratchet, ratchet);
        at += ratchet;
    }
    if (a.appDataLen) memcpy(out + at, a.appData, a.appDataLen);
    return n;
}

namespace {
size_t copyText(const uint8_t* s, size_t n, char* out, size_t cap) {
    if (cap == 0) return 0;
    if (n > cap - 1) n = cap - 1;
    memcpy(out, s, n);
    out[n] = '\0';
    return n;
}
}  // namespace

bool displayName(const uint8_t* d, size_t len, char* out, size_t cap) {
    if (cap) out[0] = '\0';
    if (d == nullptr || len == 0 || cap == 0) return false;
    // A msgpack list (fixarray or array 16): the name is its first item, a str or bin. Anything after the
    // list (Reticulum 1.6 appends a stamp extension to the app data) is ignored.
    if ((d[0] >= 0x90 && d[0] <= 0x9F) || d[0] == 0xDC) {
        size_t at = d[0] == 0xDC ? 3 : 1;
        const size_t count = d[0] == 0xDC ? (len >= 3 ? (static_cast<size_t>(d[1]) << 8 | d[2]) : 0) : (d[0] & 0x0F);
        if (count == 0 || at >= len) return false;
        const uint8_t t = d[at++];
        size_t n = 0;
        if (t >= 0xA0 && t <= 0xBF) {
            n = t & 0x1F;
        } else if ((t == 0xD9 || t == 0xC4) && at < len) {
            n = d[at++];
        } else if ((t == 0xDA || t == 0xC5) && at + 1 < len) {
            n = static_cast<size_t>(d[at]) << 8 | d[at + 1];
            at += 2;
        } else {
            return false;  // nil, or not a name
        }
        if (n == 0 || at + n > len) return false;
        return copyText(d + at, n, out, cap) > 0;
    }
    // Older formats: the app data is the name itself, as UTF-8 text (before any stamp extension).
    const size_t n = hasStamp(d, len) ? len - kStampExtLen : len;
    if (n == 0) return false;
    for (size_t i = 0; i < n; ++i)
        if (d[i] < 0x20 || d[i] == 0x7F) return false;
    return copyText(d, n, out, cap) > 0;
}

bool hasStamp(const uint8_t* d, size_t len) {
    return d != nullptr && len >= kStampExtLen && d[len - kStampExtLen] == kStampMarker;
}

namespace {
struct KnownApp {
    uint8_t hash[10];
    const char* name;
};
// SHA-256 of the full app name and aspects, first 10 bytes (what an announce carries).
constexpr KnownApp kApps[] = {
    {{0x6e, 0xc6, 0x0b, 0xc3, 0x18, 0xe2, 0xc0, 0xf0, 0xd9, 0x08}, "LXMF"},              // lxmf.delivery
    {{0xe0, 0x3a, 0x09, 0xb7, 0x7a, 0xc2, 0x1b, 0x22, 0x25, 0x8e}, "LXMF propagation"},  // lxmf.propagation
    {{0x21, 0x3e, 0x63, 0x11, 0xbc, 0xec, 0x54, 0xab, 0x4f, 0xde}, "NomadNet node"},     // nomadnetwork.node
    {{0xd1, 0x1f, 0x60, 0xfd, 0xef, 0x34, 0x93, 0xff, 0x05, 0x88}, "LXST telephony"},    // lxst.telephony
    {{0xdb, 0x37, 0x0f, 0x50, 0xa7, 0xf9, 0x2e, 0x5e, 0x51, 0xf6}, "Audio call"},        // call.audio
    {{0xe8, 0x12, 0x67, 0x12, 0xff, 0xbd, 0x9c, 0x8c, 0xe5, 0xe0}, "rnsh"},              // rnsh
    {{0xfd, 0x68, 0x80, 0x5f, 0x2e, 0xa3, 0x83, 0xc8, 0xd6, 0xf6}, "Transport probe"},   // rnstransport.probe
    {{0x48, 0x48, 0xa0, 0x53, 0xc1, 0x64, 0x15, 0xbe, 0xd6, 0xc8}, "Remote management"}, // rnstransport.remote.management
    {{0x9e, 0x05, 0x95, 0x49, 0xef, 0x49, 0xa8, 0xc6, 0x4d, 0x18}, "Blackhole info"},    // rnstransport.info.blackhole
};
}  // namespace

const char* appName(const uint8_t nameHash[10]) {
    if (nameHash == nullptr) return "";
    for (const KnownApp& k : kApps)
        if (memcmp(k.hash, nameHash, 10) == 0) return k.name;
    return "";
}

const char* packetTypeName(uint8_t type) {
    switch (type & 3) {
    case Data: return "data";
    case Announce: return "announce";
    case LinkRequest: return "link request";
    default: return "proof";
    }
}

}  // namespace mantis::reticulum
