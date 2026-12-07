// Mantis - ARP man-in-the-middle detection. See mantis_arpwatch.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_arpwatch.h"

#include <cstring>

namespace mantis::arpwatch {

namespace {

bool isZeroMac(const uint8_t mac[6]) {
    return (mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]) == 0;
}
bool isBroadcastMac(const uint8_t mac[6]) {
    return (mac[0] & mac[1] & mac[2] & mac[3] & mac[4] & mac[5]) == 0xFF;
}

}  // namespace

void Watch::reset() { count_ = 0; }

const Binding& Watch::binding(int i) const {
    static const Binding empty = {};
    return (i >= 0 && i < count_) ? table_[i] : empty;
}

int Watch::ipsForMac(const uint8_t mac[6]) const {
    int n = 0;
    for (int i = 0; i < count_; ++i) {
        if (memcmp(table_[i].mac, mac, 6) == 0) ++n;
    }
    return n;
}

Alert Watch::feed(const uint8_t ip[4], const uint8_t mac[6]) {
    // Ignore meaningless senders (an unspecified or broadcast MAC, the 0.0.0.0 probe source).
    if (isZeroMac(mac) || isBroadcastMac(mac)) return Alert::None;
    if ((ip[0] | ip[1] | ip[2] | ip[3]) == 0) return Alert::None;

    Alert alert = Alert::None;

    int found = -1;
    for (int i = 0; i < count_; ++i) {
        if (memcmp(table_[i].ip, ip, 4) == 0) {
            found = i;
            break;
        }
    }

    if (found >= 0) {
        if (memcmp(table_[found].mac, mac, 6) != 0) {
            memcpy(table_[found].mac, mac, 6);
            table_[found].changed = true;
            alert = Alert::MacChanged;  // a known IP moved to a new MAC
        }
    } else if (count_ < kMaxBindings) {
        memcpy(table_[count_].ip, ip, 4);
        memcpy(table_[count_].mac, mac, 6);
        table_[count_].changed = false;
        ++count_;
    }

    // One MAC claiming several IPs is the signature of a host poisoning the segment.
    if (ipsForMac(mac) >= kMultiClaimThreshold && alert == Alert::None) {
        alert = Alert::MultiClaim;
    }
    return alert;
}

}  // namespace mantis::arpwatch
