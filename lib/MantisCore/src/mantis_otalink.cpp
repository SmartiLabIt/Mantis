// Mantis - the update over the air on the S3<->C5 link. See mantis_otalink.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_otalink.h"

namespace mantis::otalink {

size_t fitStuffed(const uint8_t* data, size_t len, size_t budget) {
    size_t used = 0;
    size_t n = 0;
    while (n < len && n < kMaxChunk) {
        const size_t cost = (data[n] == 0x7E || data[n] == 0x7D) ? 2 : 1;
        if (used + cost > budget) break;
        used += cost;
        ++n;
    }
    return n;
}

uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc) {
    // Four bits at a time: a 16-entry table, fast enough for a link's pieces and small in flash.
    static const uint32_t kNibble[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
                                         0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
                                         0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        crc = (crc >> 4) ^ kNibble[crc & 0x0F];
        crc = (crc >> 4) ^ kNibble[crc & 0x0F];
    }
    return ~crc;
}

void testPattern(uint8_t* out, size_t len) {
    uint32_t x = 0x9E3779B9u;
    for (size_t i = 0; i < len; ++i) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        out[i] = static_cast<uint8_t>(x);
    }
}

}  // namespace mantis::otalink
