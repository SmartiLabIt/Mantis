// Mantis - NetBIOS node-status query/parse. See mantis_netbios.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_netbios.h"

#include <cstring>

namespace mantis::netbios {

namespace {
// The encoded NetBIOS name for "*" (0x2A then 15 nulls), first-level encoded: each nibble + 'A'.
// 0x2A -> 'C','K'; 0x00 -> 'A','A'. So "CK" followed by "AA" fifteen times.
void writeStarName(uint8_t* p) {
    p[0] = 0x20;  // length of the encoded name
    p[1] = 'C';
    p[2] = 'K';
    for (int i = 0; i < 15; ++i) {
        p[3 + i * 2] = 'A';
        p[4 + i * 2] = 'A';
    }
    p[33] = 0x00;  // end of name
}
}  // namespace

size_t buildQuery(uint8_t* out, size_t cap) {
    if (out == nullptr || cap < kQueryLen) return 0;
    memset(out, 0, kQueryLen);
    // Header
    out[0] = 0x0A;  // transaction id
    out[1] = 0x0A;
    out[2] = 0x00;  // flags: standard query, not broadcast
    out[3] = 0x00;
    out[4] = 0x00;  // QDCOUNT = 1
    out[5] = 0x01;
    // ANCOUNT, NSCOUNT, ARCOUNT already 0
    // Question: name (34 bytes), type NBSTAT (0x0021), class IN (0x0001)
    writeStarName(out + 12);  // 12..45
    out[46] = 0x00;  // type NBSTAT
    out[47] = 0x21;
    out[48] = 0x00;  // class IN
    out[49] = 0x01;
    return kQueryLen;
}

bool parseName(const uint8_t* reply, size_t len, char* name, size_t cap) {
    if (reply == nullptr || name == nullptr || cap == 0) return false;
    // Header(12) + answer name(34) + type(2)+class(2)+ttl(4)+rdlength(2) = 56, then RDATA: num names.
    if (len < 57) return false;
    const uint8_t numNames = reply[56];
    size_t off = 57;
    for (uint8_t i = 0; i < numNames; ++i) {
        if (off + 18 > len) break;
        const uint8_t* entry = reply + off;        // 15 chars + 1 type + 2 flag bytes
        const uint8_t type = entry[15];
        const uint16_t flags = (uint16_t)((entry[16] << 8) | entry[17]);
        const bool group = (flags & 0x8000) != 0;
        if (type == 0x00 && !group) {              // unique workstation name = the computer name
            int end = 15;
            while (end > 0 && entry[end - 1] == ' ') --end;  // trim trailing spaces
            size_t n = (size_t)end < cap - 1 ? (size_t)end : cap - 1;
            for (size_t k = 0; k < n; ++k) {
                const uint8_t c = entry[k];
                name[k] = (c >= 0x20 && c < 0x7F) ? (char)c : '.';
            }
            name[n] = '\0';
            return n > 0;
        }
        off += 18;
    }
    return false;
}

}  // namespace mantis::netbios
