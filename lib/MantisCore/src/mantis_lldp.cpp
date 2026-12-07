// Mantis - parse LLDP and CDP neighbour frames. See mantis_lldp.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_lldp.h"

#include <cstdio>
#include <cstring>

namespace mantis::lldp {

namespace {

void copyText(char* dst, size_t cap, const uint8_t* src, size_t len) {
    if (cap == 0) return;
    size_t n = len < cap - 1 ? len : cap - 1;
    for (size_t i = 0; i < n; ++i) {
        const uint8_t c = src[i];
        dst[i] = (c >= 0x20 && c < 0x7F) ? (char)c : '.';  // printable, keep it a clean label
    }
    dst[n] = '\0';
}

void macToText(char* dst, size_t cap, const uint8_t* m) {
    snprintf(dst, cap, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

bool hasAny(const Neighbour& n) { return n.chassis[0] || n.port[0] || n.name[0]; }

}  // namespace

bool isLldpDest(const uint8_t dst[6]) {
    static const uint8_t m[6] = {0x01, 0x80, 0xC2, 0x00, 0x00, 0x0E};
    return memcmp(dst, m, 6) == 0;
}
bool isCdpDest(const uint8_t dst[6]) {
    static const uint8_t m[6] = {0x01, 0x00, 0x0C, 0xCC, 0xCC, 0xCC};
    return memcmp(dst, m, 6) == 0;
}

bool parseLldp(const uint8_t* lldpdu, size_t len, Neighbour& out) {
    if (lldpdu == nullptr) return false;
    out = Neighbour{};
    strncpy(out.protocol, "LLDP", sizeof(out.protocol) - 1);

    size_t i = 0;
    while (i + 2 <= len) {
        const uint8_t type = lldpdu[i] >> 1;
        const uint16_t tlen = (uint16_t)(((lldpdu[i] & 0x01) << 8) | lldpdu[i + 1]);
        const uint8_t* v = lldpdu + i + 2;
        if (type == 0) break;                 // end of LLDPDU
        if (i + 2 + tlen > len) break;         // truncated
        switch (type) {
            case 1:  // Chassis ID: subtype + value
                if (tlen >= 2) {
                    if (v[0] == 4 && tlen - 1 >= 6) macToText(out.chassis, sizeof(out.chassis), v + 1);
                    else copyText(out.chassis, sizeof(out.chassis), v + 1, tlen - 1);
                }
                break;
            case 2:  // Port ID: subtype + value
                if (tlen >= 2) {
                    if (v[0] == 3 && tlen - 1 >= 6) macToText(out.port, sizeof(out.port), v + 1);
                    else copyText(out.port, sizeof(out.port), v + 1, tlen - 1);
                }
                break;
            case 5:  // System name
                copyText(out.name, sizeof(out.name), v, tlen);
                break;
            case 6:  // System description
                copyText(out.platform, sizeof(out.platform), v, tlen);
                break;
            case 8:  // Management address: addrlen, addr subtype, addr, ...
                if (tlen >= 2) {
                    const uint8_t addrLen = v[0];  // includes the subtype byte
                    if (addrLen == 5 && v[1] == 1) memcpy(out.mgmtIp, v + 2, 4);  // IPv4
                }
                break;
            case 127:  // Org-specific: OUI(3) + subtype(1) + value
                if (tlen >= 4) {
                    const bool is8021 = (v[0] == 0x00 && v[1] == 0x80 && v[2] == 0xC2);
                    if (is8021 && v[3] == 1 && tlen >= 6) {  // Port VLAN ID
                        out.vlan = (uint16_t)((v[4] << 8) | v[5]);
                    }
                }
                break;
            default:
                break;
        }
        i += 2 + tlen;
    }
    out.valid = hasAny(out);
    return out.valid;
}

bool parseCdp(const uint8_t* frame, size_t len, Neighbour& out) {
    if (frame == nullptr || len < 26) return false;
    // Ethernet(14) + LLC/SNAP(8: AA AA 03 00 00 0C 20 00) + CDP header(4: ver, ttl, cksum)
    if (!(frame[14] == 0xAA && frame[15] == 0xAA && frame[16] == 0x03 && frame[17] == 0x00 &&
          frame[18] == 0x00 && frame[19] == 0x0C && frame[20] == 0x20 && frame[21] == 0x00)) {
        return false;
    }
    out = Neighbour{};
    strncpy(out.protocol, "CDP", sizeof(out.protocol) - 1);

    size_t i = 26;  // first CDP TLV
    while (i + 4 <= len) {
        const uint16_t type = (uint16_t)((frame[i] << 8) | frame[i + 1]);
        const uint16_t tlen = (uint16_t)((frame[i + 2] << 8) | frame[i + 3]);  // includes the 4-byte header
        if (tlen < 4 || i + tlen > len) break;
        const uint8_t* v = frame + i + 4;
        const uint16_t vlen = tlen - 4;
        switch (type) {
            case 0x0001: copyText(out.chassis, sizeof(out.chassis), v, vlen); break;  // Device ID
            case 0x0003: copyText(out.port, sizeof(out.port), v, vlen); break;        // Port ID
            case 0x0006: copyText(out.platform, sizeof(out.platform), v, vlen); break;  // Platform
            case 0x000A:  // Native VLAN
                if (vlen >= 2) out.vlan = (uint16_t)((v[0] << 8) | v[1]);
                break;
            default: break;
        }
        i += tlen;
    }
    if (out.name[0] == '\0') strncpy(out.name, out.chassis, sizeof(out.name) - 1);
    out.valid = hasAny(out);
    return out.valid;
}

}  // namespace mantis::lldp
