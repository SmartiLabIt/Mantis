// Mantis - reading MeshCore LoRa packets. See mantis_meshcore.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_meshcore.h"

#include <string.h>

namespace mantis::meshcore {

namespace {

// The community presets for the EU 868 band, from the MeshCore app's suggested radio settings.
const Preset kPresets[] = {
    {"EU/UK Narrow", "EU, UK, Switzerland", 869618000u, 62500u, 8, 8},
    {"Narrow SF7", "Netherlands, Hungary, Slovakia, Portugal", 869618000u, 62500u, 7, 5},
    {"CZ Narrow", "Czech Republic", 869432000u, 62500u, 7, 5},
    {"EU/UK Long", "the former EU/UK default (deprecated)", 869525000u, 250000u, 11, 5},
};
constexpr int kPresetN = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

uint32_t get32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int b64Val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

}  // namespace

int presetCount() { return kPresetN; }
const Preset& preset(int i) { return kPresets[(i >= 0 && i < kPresetN) ? i : 0]; }

bool parsePacket(const uint8_t* in, size_t len, Packet& p) {
    p = Packet{};
    if (in == nullptr || len < 3) return false;
    size_t i = 0;
    p.header = in[i++];
    if (p.transport()) {
        if (len < i + 4) return false;
        p.transportCode[0] = static_cast<uint16_t>(in[i] | (in[i + 1] << 8));
        p.transportCode[1] = static_cast<uint16_t>(in[i + 2] | (in[i + 3] << 8));
        i += 4;
    }
    if (i >= len) return false;
    p.pathLenByte = in[i++];
    p.hashSize = static_cast<uint8_t>((p.pathLenByte >> 6) + 1);
    p.hopCount = p.pathLenByte & 0x3F;
    if (p.hashSize == 4) return false;  // reserved
    p.pathBytes = static_cast<size_t>(p.hopCount) * p.hashSize;
    if (p.pathBytes > kMaxPath || i + p.pathBytes >= len) return false;  // the payload must not be empty
    p.path = in + i;
    i += p.pathBytes;
    p.payload = in + i;
    p.payloadLen = len - i;
    return p.payloadLen <= kMaxPayload;
}

uint32_t packetId(const Packet& p) {
    uint32_t h = 2166136261u;
    auto mix = [&h](uint8_t b) {
        h ^= b;
        h *= 16777619u;
    };
    mix(p.payloadType());
    if (p.payloadType() == Trace) mix(p.pathLenByte);  // a trace can pass the same node on its way back
    for (size_t i = 0; i < p.payloadLen; ++i) mix(p.payload[i]);
    return h;
}

bool parseAdvert(const uint8_t* payload, size_t len, AdvertInfo& a) {
    a = AdvertInfo{};
    if (payload == nullptr || len < kPubKeyLen + 4 + kSignatureLen) return false;
    a.pubKey = payload;
    a.timestamp = get32(payload + kPubKeyLen);
    a.signature = payload + kPubKeyLen + 4;
    const uint8_t* app = payload + kPubKeyLen + 4 + kSignatureLen;
    size_t appLen = len - (kPubKeyLen + 4 + kSignatureLen);
    if (appLen > kMaxName) appLen = kMaxName;  // the firmware reads 32 bytes of advert data at most
    if (appLen == 0) return true;
    a.flags = app[0];
    a.type = a.flags & 0x0F;
    size_t i = 1;
    if (a.flags & 0x10) {
        if (i + 8 > appLen) return false;
        a.latE6 = static_cast<int32_t>(get32(app + i));
        a.lonE6 = static_cast<int32_t>(get32(app + i + 4));
        a.hasLocation = true;
        i += 8;
    }
    if (a.flags & 0x20) i += 2;  // feature 1, reserved
    if (a.flags & 0x40) i += 2;  // feature 2, reserved
    if (i > appLen) return false;
    if (a.flags & 0x80) {
        size_t n = appLen - i;
        if (n > kMaxName) n = kMaxName;
        memcpy(a.name, app + i, n);
        a.name[n] = '\0';
        for (size_t k = 0; k < n; ++k) {
            if (a.name[k] == '\0') break;
            if (static_cast<uint8_t>(a.name[k]) < 0x20) a.name[k] = ' ';
        }
    }
    return true;
}

bool parseGroup(const uint8_t* payload, size_t len, GroupInfo& g) {
    g = GroupInfo{};
    if (payload == nullptr || len < 1 + kMacLen + kBlock) return false;
    g.channelHash = payload[0];
    g.mac = payload + 1;
    g.cipher = payload + 1 + kMacLen;
    g.cipherLen = len - 1 - kMacLen;
    return g.cipherLen % kBlock == 0;
}

bool parseAddressed(const uint8_t* payload, size_t len, AddressedInfo& a) {
    a = AddressedInfo{};
    if (payload == nullptr || len < 2 + kMacLen + kBlock) return false;
    a.dest = payload[0];
    a.src = payload[1];
    a.cipherLen = len - 2 - kMacLen;
    return a.cipherLen % kBlock == 0;
}

bool parseAnon(const uint8_t* payload, size_t len, AnonInfo& a) {
    a = AnonInfo{};
    if (payload == nullptr || len < 1 + kPubKeyLen + kMacLen + kBlock) return false;
    a.dest = payload[0];
    a.pubKey = payload + 1;
    return (len - 1 - kPubKeyLen - kMacLen) % kBlock == 0;
}

bool parseTrace(const uint8_t* payload, size_t len, TraceInfo& t) {
    t = TraceInfo{};
    if (payload == nullptr || len < 9) return false;
    t.tag = get32(payload);
    t.hashSize = static_cast<uint8_t>(1u << (payload[8] & 0x03));
    t.hops = static_cast<uint8_t>((len - 9) / t.hashSize);
    return true;
}

bool parseControl(const uint8_t* payload, size_t len, ControlInfo& c) {
    c = ControlInfo{};
    if (payload == nullptr || len < 1) return false;
    c.subType = payload[0] >> 4;
    if (c.subType == 0x9) {  // discover response
        if (len < 6 + 8) return false;
        c.nodeType = payload[0] & 0x0F;
        c.snrX4 = static_cast<int8_t>(payload[1]);
        c.key = payload + 6;
        c.keyLen = len - 6;
    }
    return true;
}

bool parseText(const uint8_t* plain, size_t len, TextInfo& t) {
    t = TextInfo{};
    if (plain == nullptr || len < 5) return false;
    t.timestamp = get32(plain);
    t.txtType = plain[4] >> 2;
    t.attempt = plain[4] & 0x03;
    t.text = reinterpret_cast<const char*>(plain + 5);
    size_t n = 0;
    while (n < len - 5 && t.text[n] != '\0') ++n;  // the padding is zeros
    t.textLen = n;
    return true;
}

bool splitSender(const char* text, size_t len, char* name, size_t nameCap, const char*& body, size_t& bodyLen) {
    body = text;
    bodyLen = len;
    if (nameCap > 0) name[0] = '\0';
    const size_t limit = len < kMaxName + 2 ? len : kMaxName + 2;
    for (size_t i = 1; i + 1 < limit; ++i) {
        if (text[i] == ':' && text[i + 1] == ' ') {
            if (nameCap > 0) {
                const size_t n = i < nameCap - 1 ? i : nameCap - 1;
                memcpy(name, text, n);
                name[n] = '\0';
            }
            body = text + i + 2;
            bodyLen = len - i - 2;
            return true;
        }
    }
    return false;
}

void publicKey(uint8_t key[16]) {
    static const uint8_t k[16] = {0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a,
                                  0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72};
    memcpy(key, k, 16);
}

size_t decodeKey(const char* text, uint8_t out[32]) {
    if (text == nullptr) return 0;
    const size_t n = strlen(text);
    bool hex = n == 32 || n == 64;
    for (size_t i = 0; hex && i < n; ++i) hex = hexVal(text[i]) >= 0;
    if (hex) {
        for (size_t i = 0; i < n / 2; ++i)
            out[i] = static_cast<uint8_t>(hexVal(text[2 * i]) << 4 | hexVal(text[2 * i + 1]));
        return n / 2;
    }
    // base64: 16 bytes = 22 characters (+ "=="), 32 bytes = 43 (+ "=")
    uint32_t acc = 0;
    int bits = 0;
    size_t k = 0;
    for (size_t i = 0; i < n; ++i) {
        if (text[i] == '=') {
            for (size_t j = i; j < n; ++j)
                if (text[j] != '=') return 0;
            break;
        }
        const int v = b64Val(text[i]);
        if (v < 0) return 0;
        acc = (acc << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (k >= 32) return 0;
            out[k++] = static_cast<uint8_t>(acc >> bits);
        }
    }
    return (k == 16 || k == 32) ? k : 0;
}

const char* nodeTypeName(uint8_t type) {
    switch (type) {
    case TypeChat: return "chat";
    case TypeRepeater: return "repeater";
    case TypeRoom: return "room";
    case TypeSensor: return "sensor";
    default: return "";
    }
}

const char* payloadTypeName(uint8_t type) {
    switch (type) {
    case Req: return "request";
    case Response: return "response";
    case TxtMsg: return "direct text";
    case Ack: return "ack";
    case Advert: return "advert";
    case GrpTxt: return "group text";
    case GrpData: return "group data";
    case AnonReq: return "login";
    case PathRet: return "path";
    case Trace: return "trace";
    case Multipart: return "multipart";
    case Control: return "control";
    case RawCustom: return "custom";
    default: return "reserved";
    }
}

const char* routeTypeName(uint8_t route) {
    switch (route & 0x03) {
    case TransportFlood: return "flood+t";
    case Flood: return "flood";
    case Direct: return "direct";
    default: return "direct+t";
    }
}

}  // namespace mantis::meshcore
