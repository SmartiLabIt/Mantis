// Mantis - recognise SmartiLab LoopMaxPro devices.
//
// Pure C++, no hardware. Two signatures, both from the LoopMaxPro firmware:
//   - in access-point mode a device announces the SSID "LoopMax-XXXX" (XXXX = the last two bytes
//     of its MAC, in hex);
//   - on a local network every device announces the DNS-SD service "_loopmaxpro._tcp" with its
//     name, product and version in the TXT record.
//
// This file holds the SSID match and a small store of the devices found (by access-point scan or
// by mDNS). The host tests check it (test/test_loopmax).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::loopmax {

// The DNS-SD service a LoopMaxPro device announces on the network (proto "_tcp").
constexpr const char* kService = "loopmaxpro";

// True if `ssid` is a LoopMaxPro access point ("LoopMax-XXXX"). The suffix after "LoopMax-" is
// copied into `suffix` (e.g. "A6F4"); false if there is no suffix.
bool matchAp(const char* ssid, char* suffix, size_t size);

// One LoopMaxPro device, from an access-point scan and/or an mDNS answer.
struct Device {
    char key[32] = "";      // identity used to de-duplicate: the SSID (AP) or the mDNS host (LAN)
    char name[32] = "";     // friendly name (the SSID, or the TXT "name")
    char product[24] = "";  // TXT "product"
    char version[16] = "";  // TXT "version"
    uint8_t ip[4] = {};     // 0.0.0.0 when not known (AP-only)
    bool ap = false;        // seen as an access point
    bool lan = false;       // found on the network by mDNS
    int8_t rssi = 0;        // access-point signal
    uint8_t channel = 0;
};

// Collects the devices found, one record per key. A second report for the same key merges in:
// the ap/lan flags are OR-ed and any non-empty field overwrites.
class Devices {
public:
    static constexpr int kMax = 24;

    void reset();
    int count() const { return count_; }
    const Device& at(int i) const { return devs_[i]; }

    // Add or merge a device. Returns its index, or -1 if the key is empty or the store is full.
    int add(const Device& d);

private:
    Device devs_[kMax];
    int count_ = 0;
};

}  // namespace mantis::loopmax
