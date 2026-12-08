// Mantis - sub-GHz OOK decode/encode (EV1527 / PT2262 family). See mantis_subghz.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_subghz.h"

namespace mantis::subghz {

int ookEncode(uint32_t code, int bits, uint16_t pulseUs, uint16_t* out, int cap) {
    // pulseUs must leave room for the 31*Te sync gap in a uint16_t duration (31*2000 = 62000).
    if (out == nullptr || bits < 1 || bits > 32 || pulseUs == 0 || pulseUs > 2000) return -1;
    const int need = bits * 2 + 2;  // data pairs + the sync pair
    if (cap < need) return -1;
    const uint16_t shortP = pulseUs;
    const uint16_t longP = static_cast<uint16_t>(3u * pulseUs);
    int k = 0;
    for (int i = bits - 1; i >= 0; --i) {  // MSB first
        const bool one = (code >> i) & 1u;
        out[k++] = one ? longP : shortP;   // high
        out[k++] = one ? shortP : longP;   // low
    }
    out[k++] = shortP;                               // sync high (1*Te)
    out[k++] = static_cast<uint16_t>(31u * pulseUs); // sync low (31*Te)
    return k;
}

bool ookDecode(const uint16_t* durations, int n, uint32_t& code, int& bits) {
    if (durations == nullptr || n < 6 || (n % 2) != 0) return false;
    const int pairs = n / 2;
    const int dataPairs = pairs - 1;  // the last pair is the sync (short high, long low)
    if (dataPairs < 4 || dataPairs > 32) return false;

    // Base pulse Te ~ the shortest data pulse (a '1' low or a '0' high is 1*Te).
    uint16_t te = 0xFFFF;
    for (int i = 0; i < dataPairs * 2; ++i)
        if (durations[i] != 0 && durations[i] < te) te = durations[i];
    if (te == 0xFFFF || te == 0) return false;

    // The sync gap (the frame's final low) must be clearly long (>= 10*Te).
    const uint16_t syncLow = durations[n - 1];
    if (static_cast<int>(syncLow) < static_cast<int>(te) * 10) return false;

    uint32_t v = 0;
    for (int i = 0; i < dataPairs; ++i) {
        const uint16_t hi = durations[2 * i];
        const uint16_t lo = durations[2 * i + 1];
        if (hi == 0 || lo == 0) return false;
        // '1' = long high + short low; '0' = short high + long low. Equal is ambiguous -> reject.
        if (hi == lo) return false;
        v = (v << 1) | (hi > lo ? 1u : 0u);
    }
    code = v;
    bits = dataPairs;
    return true;
}

}  // namespace mantis::subghz
