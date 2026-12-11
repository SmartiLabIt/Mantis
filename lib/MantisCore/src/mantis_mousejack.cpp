// Mantis - Mousejack detection. See mantis_mousejack.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_mousejack.h"

#include <cstring>

namespace mantis::mousejack {

uint16_t crc16Bits(const uint8_t* data, size_t bitLen) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < bitLen; ++i) {
        const uint8_t bit = (data[i >> 3] >> (7 - (i & 7))) & 1u;
        const uint16_t msb = (crc >> 15) & 1u;
        crc = static_cast<uint16_t>(crc << 1);
        if (msb ^ bit) crc = static_cast<uint16_t>(crc ^ 0x1021);
    }
    return crc;
}

void Registry::reset() {
    count_ = 0;
    for (int i = 0; i < kMax; ++i) dev_[i] = Device{};
}

int Registry::record(const uint8_t* address, uint8_t channel, uint8_t len) {
    if (address == nullptr) return -1;
    for (int i = 0; i < count_; ++i) {
        if (memcmp(dev_[i].address, address, kAddrLen) == 0) {
            dev_[i].channel = channel;
            if (dev_[i].packets < 0xFFFF) ++dev_[i].packets;
            if (len > dev_[i].maxLen) dev_[i].maxLen = len;
            return i;
        }
    }
    if (count_ >= kMax) return -1;
    Device& d = dev_[count_];
    memcpy(d.address, address, kAddrLen);
    d.channel = channel;
    d.packets = 1;
    d.maxLen = len;
    return count_++;
}

void Registry::load(const Device* devs, int n) {
    if (n < 0) n = 0;
    if (n > kMax) n = kMax;
    count_ = n;
    for (int i = 0; i < n; ++i) dev_[i] = devs[i];
    for (int i = n; i < kMax; ++i) dev_[i] = Device{};
}

}  // namespace mantis::mousejack
