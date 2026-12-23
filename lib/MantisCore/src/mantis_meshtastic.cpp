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
        else if (f == 8 && wt == 2) u.hasPublicKey = n > 0;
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

}  // namespace mantis::mesh
