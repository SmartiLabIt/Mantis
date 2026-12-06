// Mantis - LoopMaxPro device recognition. See mantis_loopmax.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_loopmax.h"

#include <cstring>
#include <cctype>

namespace mantis::loopmax {

namespace {
constexpr char kPrefix[] = "loopmax-";       // matched without case
constexpr size_t kPrefixLen = sizeof(kPrefix) - 1;

void copyInto(char* dst, size_t size, const char* src) {
    if (dst == nullptr || size == 0) return;
    size_t i = 0;
    for (; src != nullptr && src[i] != '\0' && i < size - 1; ++i) dst[i] = src[i];
    dst[i] = '\0';
}
}  // namespace

bool matchAp(const char* ssid, char* suffix, size_t size) {
    if (suffix != nullptr && size > 0) suffix[0] = '\0';
    if (ssid == nullptr) return false;
    for (size_t i = 0; i < kPrefixLen; ++i) {
        if (tolower(static_cast<unsigned char>(ssid[i])) != kPrefix[i]) return false;
    }
    const char* s = ssid + kPrefixLen;
    if (*s == '\0') return false;  // "LoopMax-" with no suffix: not a device SSID
    copyInto(suffix, size, s);
    return true;
}

void Devices::reset() {
    for (int i = 0; i < kMax; ++i) devs_[i] = Device{};
    count_ = 0;
}

int Devices::add(const Device& d) {
    if (d.key[0] == '\0') return -1;
    int idx = -1;
    for (int i = 0; i < count_; ++i) {
        if (strcmp(devs_[i].key, d.key) == 0) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        if (count_ >= kMax) return -1;
        idx = count_++;
        devs_[idx] = d;
        return idx;
    }
    // Merge into the existing record.
    Device& e = devs_[idx];
    e.ap = e.ap || d.ap;
    e.lan = e.lan || d.lan;
    if (d.name[0]) copyInto(e.name, sizeof(e.name), d.name);
    if (d.product[0]) copyInto(e.product, sizeof(e.product), d.product);
    if (d.version[0]) copyInto(e.version, sizeof(e.version), d.version);
    if (d.ip[0] || d.ip[1] || d.ip[2] || d.ip[3]) memcpy(e.ip, d.ip, 4);
    if (d.rssi != 0) e.rssi = d.rssi;
    if (d.channel != 0) e.channel = d.channel;
    return idx;
}

}  // namespace mantis::loopmax
