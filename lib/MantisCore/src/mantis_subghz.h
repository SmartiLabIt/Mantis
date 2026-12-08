// Mantis - sub-GHz OOK decode/encode, for the CC1101 tool (record and replay YOUR OWN remote).
//
// Pure C++, no hardware. In async OOK mode the CC1101 gives a raw on/off pulse train, which the tool
// captures as a list of high/low durations (microseconds) and feeds here. This decodes and encodes
// the EV1527 / PT2262 family - the fixed-code OOK used by most gate and garage remotes - as data bits
// (bit '1' = a long pulse then a short gap, '0' = a short pulse then a long gap) ended by a long sync
// gap. Decoding is ratio-based (long vs short), so it works at whatever base pulse a remote uses.
// Host tests: test/test_subghz. Responsible use: your own remotes only (see docs/responsible-use.md).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::subghz {

// The base pulse Te of the EV1527 / PT2262 family (microseconds). Encode uses it; decode auto-scales.
constexpr uint16_t kDefaultPulseUs = 350;

// Encode the low `bits` of `code` (sent MSB first) as an OOK pulse train: bit '1' = 3*Te high + 1*Te
// low, bit '0' = 1*Te high + 3*Te low, then the sync gap (1*Te high + 31*Te low). Writes alternating
// high/low durations into `out`. Returns the count (bits*2 + 2), or -1 if bits is out of 1..32 or it
// does not fit. `pulseUs` must be small enough that 31*pulseUs fits (<= ~2000).
int ookEncode(uint32_t code, int bits, uint16_t pulseUs, uint16_t* out, int cap);
inline int ookEncode(uint32_t code, int bits, uint16_t* out, int cap) {
    return ookEncode(code, bits, kDefaultPulseUs, out, cap);
}

// Decode one captured frame: the data bit pairs (high, low) followed by the long sync gap. Classifies
// each bit by which of its two pulses is longer, so the exact base pulse does not matter. Returns
// true with `code` and `bits` (4..32) when it finds a valid frame ended by a clear sync gap.
bool ookDecode(const uint16_t* durations, int n, uint32_t& code, int& bits);

}  // namespace mantis::subghz
