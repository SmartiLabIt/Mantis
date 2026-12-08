// Mantis - infrared remote decode/encode, for the IR tool (VS1838B receiver + 940 nm LED).
//
// Pure C++, no hardware. The IR tool captures a remote's burst as a list of mark/space durations (in
// microseconds) with the RMT peripheral and feeds them here; to replay, it encodes a code back into
// durations and drives the LED. This decodes and encodes the NEC protocol (by far the most common on
// consumer remotes), including its repeat frame; anything else the tool keeps and replays as the raw
// durations it captured. Host tests: test/test_ir.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::ir {

enum class Protocol : uint8_t { Unknown, Nec, NecRepeat };

struct Decoded {
    Protocol protocol = Protocol::Unknown;
    uint16_t address = 0;  // NEC: 8-bit address, or the 16-bit address for extended NEC
    uint8_t command = 0;   // NEC: 8-bit command
    uint32_t raw = 0;      // the full 32-bit NEC word as sent (LSB first)
    bool extended = false; // true when the address byte is not the inverse-checked 8-bit form
};

// NEC timing, microseconds (what encode produces and decode expects, within tolerance).
constexpr uint16_t kNecLeadMark = 9000;
constexpr uint16_t kNecLeadSpace = 4500;
constexpr uint16_t kNecRepeatSpace = 2250;
constexpr uint16_t kNecBitMark = 560;
constexpr uint16_t kNecZeroSpace = 560;
constexpr uint16_t kNecOneSpace = 1690;

// Decode a captured mark/space sequence (alternating, starting with the leading mark; `n` durations)
// as NEC. Returns true and fills `out` for a data frame or a repeat frame; false otherwise.
bool decodeNec(const uint16_t* durations, int n, Decoded& out);

// Encode a standard NEC frame (8-bit address + command, each followed by its inverse) into `out`
// (capacity `cap` durations). Returns the count written (67), or -1 if it does not fit.
int encodeNec(uint8_t address, uint8_t command, uint16_t* out, int cap);

// Encode an NEC repeat frame (lead mark, 2.25 ms space, 560 us mark). Returns 3, or -1.
int encodeNecRepeat(uint16_t* out, int cap);

}  // namespace mantis::ir
