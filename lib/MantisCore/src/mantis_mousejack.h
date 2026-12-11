// Mantis - Mousejack detection: validate 2.4 GHz nRF24 Enhanced ShockBurst packets and list the
// wireless mouse/keyboard dongles seen.
//
// Pure C++, no hardware. Wireless mice and keyboards (Logitech, Microsoft and others) use nRF24
// Enhanced ShockBurst. Captured in the radio's promiscuous mode, a candidate is a real packet only
// if its trailing CRC-16 checks out over the address + control + payload bits; this is the filter
// that turns radio noise into actual devices. The tool feeds validated packets to a Registry that
// dedupes by address and counts them. The host tests check it (test/test_mousejack). The radio
// capture lives in the tool (src/tools/mousejack).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::mousejack {

// CRC-16/CCITT-FALSE (polynomial 0x1021, initial 0xFFFF, no final XOR, MSB first) over the first
// `bitLen` bits of `data`. Enhanced ShockBurst uses this, and a captured packet is bit-unaligned,
// so the CRC is computed bit by bit. For whole bytes, bitLen = len * 8.
uint16_t crc16Bits(const uint8_t* data, size_t bitLen);

// Convenience for whole bytes.
inline uint16_t crc16(const uint8_t* data, size_t len) { return crc16Bits(data, len * 8); }

constexpr int kAddrLen = 5;

struct Device {
    uint8_t address[kAddrLen];  // the ESB address of the dongle
    uint8_t channel;            // the channel it was last seen on
    uint16_t packets;           // validated packets attributed to it
    uint8_t maxLen;             // the largest payload length seen (a hint at mouse vs keyboard)
};

// A small table of the dongles seen, deduped by address.
class Registry {
public:
    static constexpr int kMax = 24;

    void reset();
    // Record one validated packet from `address` on `channel` with payload length `len`. Returns the
    // device's index (existing or newly added), or -1 if the table is full and the address is new.
    int record(const uint8_t* address, uint8_t channel, uint8_t len);

    // Replace the whole table with `n` devices (clamped to kMax). Used to ingest a snapshot received
    // from the other board over the link, when the radio is on the C5.
    void load(const Device* devs, int n);

    int count() const { return count_; }
    const Device& at(int i) const { return dev_[i]; }

private:
    Device dev_[kMax] = {};
    int count_ = 0;
};

}  // namespace mantis::mousejack
