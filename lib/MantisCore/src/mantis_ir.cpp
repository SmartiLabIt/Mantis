// Mantis - infrared NEC decode/encode. See mantis_ir.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_ir.h"

namespace mantis::ir {

namespace {

// True if a measured duration is within tolerance of the target (about one third, plus a floor for
// the short pulses): IR timings vary with the receiver and distance.
bool near(uint16_t v, uint16_t target) {
    const int tol = target / 3 + 120;
    int lo = static_cast<int>(target) - tol;
    if (lo < 0) lo = 0;
    const int hi = static_cast<int>(target) + tol;
    const int x = static_cast<int>(v);
    return x >= lo && x <= hi;
}

}  // namespace

bool decodeNec(const uint16_t* durations, int n, Decoded& out) {
    if (durations == nullptr || n < 3) return false;
    if (!near(durations[0], kNecLeadMark)) return false;

    if (near(durations[1], kNecRepeatSpace)) {  // a repeat frame: lead mark, 2.25 ms space, mark
        out = Decoded{};
        out.protocol = Protocol::NecRepeat;
        return true;
    }
    if (!near(durations[1], kNecLeadSpace)) return false;
    if (n < 2 + 64) return false;  // 32 bits = 64 durations after the lead pair

    uint32_t word = 0;
    for (int i = 0; i < 32; ++i) {
        const uint16_t mark = durations[2 + i * 2];
        const uint16_t space = durations[2 + i * 2 + 1];
        if (!near(mark, kNecBitMark)) return false;
        if (near(space, kNecOneSpace))
            word |= (1u << i);  // NEC sends the word LSB first
        else if (!near(space, kNecZeroSpace))
            return false;
    }

    const uint8_t b0 = word & 0xFF;
    const uint8_t b1 = (word >> 8) & 0xFF;
    const uint8_t b2 = (word >> 16) & 0xFF;
    const uint8_t b3 = (word >> 24) & 0xFF;
    if (b3 != static_cast<uint8_t>(~b2)) return false;  // the command's inverse must check out

    out = Decoded{};
    out.protocol = Protocol::Nec;
    out.command = b2;
    out.raw = word;
    if (b1 == static_cast<uint8_t>(~b0)) {
        out.address = b0;        // standard 8-bit address (inverse confirmed)
        out.extended = false;
    } else {
        out.address = static_cast<uint16_t>(b0 | (b1 << 8));  // extended 16-bit address
        out.extended = true;
    }
    return true;
}

int encodeNec(uint8_t address, uint8_t command, uint16_t* out, int cap) {
    constexpr int kNeed = 2 + 64 + 1;  // lead pair + 32 bits + stop mark = 67
    if (out == nullptr || cap < kNeed) return -1;
    const uint32_t word = static_cast<uint32_t>(address) |
                          (static_cast<uint32_t>(static_cast<uint8_t>(~address)) << 8) |
                          (static_cast<uint32_t>(command) << 16) |
                          (static_cast<uint32_t>(static_cast<uint8_t>(~command)) << 24);
    int k = 0;
    out[k++] = kNecLeadMark;
    out[k++] = kNecLeadSpace;
    for (int i = 0; i < 32; ++i) {
        out[k++] = kNecBitMark;
        out[k++] = (word & (1u << i)) ? kNecOneSpace : kNecZeroSpace;
    }
    out[k++] = kNecBitMark;  // stop mark
    return k;
}

int encodeNecRepeat(uint16_t* out, int cap) {
    if (out == nullptr || cap < 3) return -1;
    out[0] = kNecLeadMark;
    out[1] = kNecRepeatSpace;
    out[2] = kNecBitMark;
    return 3;
}

}  // namespace mantis::ir
