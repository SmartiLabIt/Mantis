// Mantis - LoRa time on air and the transmit duty cycle. See mantis_lora_airtime.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_lora_airtime.h"

namespace mantis::lora {

namespace {

// ceil(a / b) for a possibly negative a and a positive b.
int32_t ceilDiv(int32_t a, int32_t b) { return a >= 0 ? (a + b - 1) / b : -((-a) / b); }

}  // namespace

bool ldroRequired(uint8_t sf, uint32_t bwHz) {
    if (bwHz == 0) return false;
    // Symbol time 2^SF / BW >= 16.38 ms: compare 2^SF * 1e6 / BW >= 16380 us without floating point.
    const uint64_t symUs = (static_cast<uint64_t>(1) << sf) * 1000000u / bwHz;
    return symUs >= 16380u;
}

uint32_t airtimeUs(uint8_t sf, uint32_t bwHz, uint8_t cr, uint16_t preamble, uint8_t payloadLen,
                   bool explicitHeader, bool crcOn, bool ldro) {
    if (sf < 5) sf = 5;
    if (sf > 12) sf = 12;
    if (cr < 1) cr = 1;
    if (cr > 4) cr = 4;
    if (bwHz == 0) return 0;
    const int32_t ih = explicitHeader ? 0 : 1;
    const int32_t crc = crcOn ? 1 : 0;
    const int32_t de = ldro ? 1 : 0;
    // Symbols: the preamble (+4.25, or +6.25 at SF5/6), then 8 + the payload symbols. Counted in
    // quarter symbols so the .25 stays exact.
    int32_t quarters;
    int32_t payloadSym;
    if (sf >= 7) {
        quarters = (static_cast<int32_t>(preamble) * 4) + 17;  // + 4.25
        const int32_t num = 8 * payloadLen - 4 * sf + 28 + 16 * crc - 20 * ih;
        const int32_t den = 4 * (sf - 2 * de);
        int32_t n = ceilDiv(num, den);
        if (n < 0) n = 0;
        payloadSym = 8 + n * (cr + 4);
    } else {  // SF5 / SF6 (SX126x): no 28-bit header term
        quarters = (static_cast<int32_t>(preamble) * 4) + 25;  // + 6.25
        const int32_t num = 8 * payloadLen - 4 * sf + 16 * crc - 20 * ih;
        int32_t n = ceilDiv(num, 4 * sf);
        if (n < 0) n = 0;
        payloadSym = 8 + n * (cr + 4);
    }
    quarters += payloadSym * 4;
    // time = quarters/4 * 2^SF / BW seconds = quarters * 2^SF * 1e6 / (4 * BW) us
    const uint64_t us = static_cast<uint64_t>(quarters) * (static_cast<uint64_t>(1) << sf) * 1000000u /
                        (4u * static_cast<uint64_t>(bwHz));
    return static_cast<uint32_t>(us);
}

uint16_t dutyPermilleFor(uint32_t hz) {
    const uint32_t k = hz / 1000;  // kHz
    if (k >= 863000 && k < 865000) return 1;     // 0.1 %
    if (k >= 865000 && k < 868000) return 10;    // 1 %
    if (k >= 868000 && k <= 868600) return 10;   // g1: 1 %
    if (k >= 868700 && k <= 869200) return 1;    // g2: 0.1 %
    if (k >= 869400 && k <= 869650) return 100;  // g3: 10 %
    if (k >= 869700 && k <= 870000) return 10;   // g4: 1 %
    if (k >= 433050 && k <= 434790) return 100;  // 433 MHz SRD: 10 %
    return 10;
}

int8_t maxPowerDbmFor(uint32_t hz) {
    const uint32_t k = hz / 1000;
    if (k >= 869400 && k <= 869650) return 27;   // g3: 500 mW
    if (k >= 433050 && k <= 434790) return 10;   // 10 mW
    return 14;                                   // 25 mW
}

uint32_t periodForDutyMs(uint32_t airMs, uint16_t permille, uint32_t minMs) {
    if (permille == 0) return 0xFFFFFFFFu;
    const uint64_t p = static_cast<uint64_t>(airMs) * 1000u * 115u / (static_cast<uint64_t>(permille) * 100u);
    return p < minMs ? minMs : static_cast<uint32_t>(p);
}

DutyCycle::DutyCycle(uint32_t windowMs, uint16_t permille)
    : bucketMs_(windowMs / kBuckets ? windowMs / kBuckets : 1), permille_(permille), window_(windowMs) {
    for (int i = 0; i < kBuckets; ++i) {
        id_[i] = 0xFFFFFFFFu;
        air_[i] = 0;
    }
}

uint32_t DutyCycle::budgetMs() const { return static_cast<uint32_t>(static_cast<uint64_t>(window_) * permille_ / 1000u); }

uint32_t DutyCycle::usedMs(uint32_t nowMs) const {
    const uint32_t cur = nowMs / bucketMs_;
    uint32_t sum = 0;
    for (int i = 0; i < kBuckets; ++i)
        if (id_[i] != 0xFFFFFFFFu && cur - id_[i] < static_cast<uint32_t>(kBuckets)) sum += air_[i];
    return sum;
}

bool DutyCycle::canSend(uint32_t nowMs, uint32_t airMs, uint32_t* waitMs) const {
    const uint32_t budget = budgetMs();
    const uint32_t used = usedMs(nowMs);
    if (waitMs) *waitMs = 0;
    if (used + airMs <= budget) return true;
    if (airMs > budget) return false;  // never fits
    // Free the oldest minutes until it fits: it can go once the last of them has left the window.
    const uint32_t cur = nowMs / bucketMs_;
    uint32_t freed = 0;
    for (uint32_t back = kBuckets - 1;; --back) {
        const uint32_t id = cur - back;
        const int slot = static_cast<int>(id % kBuckets);
        if (id_[slot] == id) freed += air_[slot];
        if (used - freed + airMs <= budget) {
            if (waitMs) *waitMs = (id + kBuckets) * bucketMs_ - nowMs;
            return false;
        }
        if (back == 0) break;
    }
    return false;
}

void DutyCycle::record(uint32_t nowMs, uint32_t airMs) {
    const uint32_t id = nowMs / bucketMs_;
    const int slot = static_cast<int>(id % kBuckets);
    if (id_[slot] != id) {
        id_[slot] = id;
        air_[slot] = 0;
    }
    air_[slot] += airMs;
}

}  // namespace mantis::lora
