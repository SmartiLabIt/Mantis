// Mantis - iBeacon and Eddystone decoding. See mantis_beacon.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_beacon.h"

#include <cstring>

namespace mantis::beacon {

namespace {

// Eddystone-URL scheme prefixes (byte after the frame/tx) and the expansion codes.
const char* urlScheme(uint8_t s) {
    switch (s) {
        case 0x00: return "http://www.";
        case 0x01: return "https://www.";
        case 0x02: return "http://";
        case 0x03: return "https://";
        default: return nullptr;
    }
}

const char* urlExpansion(uint8_t c) {
    switch (c) {
        case 0x00: return ".com/";
        case 0x01: return ".org/";
        case 0x02: return ".edu/";
        case 0x03: return ".net/";
        case 0x04: return ".info/";
        case 0x05: return ".biz/";
        case 0x06: return ".gov/";
        case 0x07: return ".com";
        case 0x08: return ".org";
        case 0x09: return ".edu";
        case 0x0A: return ".net";
        case 0x0B: return ".info";
        case 0x0C: return ".biz";
        case 0x0D: return ".gov";
        default: return nullptr;
    }
}

void appendStr(char* out, int outSize, int& o, const char* s) {
    for (; s != nullptr && *s != '\0' && o < outSize - 1; ++s) out[o++] = *s;
    out[o] = '\0';
}

void decodeEddystone(const uint8_t* f, uint8_t len, Beacon& b) {
    if (len < 1) return;
    switch (f[0]) {
        case 0x00:  // UID
            if (len < 18) return;
            b.type = Type::EddystoneUID;
            b.txPower = static_cast<int8_t>(f[1]);
            memcpy(b.nid, f + 2, 10);
            memcpy(b.bid, f + 12, 6);
            break;
        case 0x10: {  // URL
            if (len < 3) return;
            b.type = Type::EddystoneURL;
            b.txPower = static_cast<int8_t>(f[1]);
            int o = 0;
            appendStr(b.url, sizeof(b.url), o, urlScheme(f[2]));
            for (uint8_t i = 3; i < len && o < static_cast<int>(sizeof(b.url)) - 1; ++i) {
                const char* ex = urlExpansion(f[i]);
                if (ex != nullptr) {
                    appendStr(b.url, sizeof(b.url), o, ex);
                } else if (f[i] >= 0x20 && f[i] < 0x7F) {
                    b.url[o++] = static_cast<char>(f[i]);
                    b.url[o] = '\0';
                }
            }
            break;
        }
        case 0x20:  // TLM
            b.type = Type::EddystoneTLM;
            break;
        default:
            break;
    }
}

}  // namespace

Beacon decode(const uint8_t* adv, uint8_t len) {
    Beacon b;
    if (adv == nullptr) return b;
    for (uint8_t i = 0; i + 1 < len;) {
        const uint8_t l = adv[i];
        if (l == 0 || i + 1 + l > len) break;
        const uint8_t type = adv[i + 1];
        const uint8_t* v = adv + i + 2;
        const uint8_t vlen = static_cast<uint8_t>(l - 1);

        if (type == 0xFF && vlen >= 25) {  // manufacturer data: iBeacon?
            const uint16_t company = static_cast<uint16_t>(v[0] | (v[1] << 8));
            if (company == 0x004C && v[2] == 0x02 && v[3] == 0x15) {
                b.type = Type::IBeacon;
                memcpy(b.uuid, v + 4, 16);
                b.major = static_cast<uint16_t>((v[20] << 8) | v[21]);
                b.minor = static_cast<uint16_t>((v[22] << 8) | v[23]);
                b.txPower = static_cast<int8_t>(v[24]);
                return b;
            }
        } else if (type == 0x16 && vlen >= 2) {  // service data, 16-bit UUID: Eddystone?
            const uint16_t uuid = static_cast<uint16_t>(v[0] | (v[1] << 8));
            if (uuid == 0xFEAA) {
                decodeEddystone(v + 2, static_cast<uint8_t>(vlen - 2), b);
                if (b.type != Type::None) return b;
            }
        }
        i = static_cast<uint8_t>(i + 1 + l);
    }
    return b;
}

const char* typeName(Type t) {
    switch (t) {
        case Type::IBeacon: return "iBeacon";
        case Type::EddystoneUID: return "Eddystone UID";
        case Type::EddystoneURL: return "Eddystone URL";
        case Type::EddystoneTLM: return "Eddystone TLM";
        case Type::None: return "";
    }
    return "";
}

}  // namespace mantis::beacon
