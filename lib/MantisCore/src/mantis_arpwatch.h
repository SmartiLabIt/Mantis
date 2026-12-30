// Mantis - watch ARP for the signs of a man-in-the-middle, from the (IP, MAC) pairs seen on the wire.
//
// Pure C++, no hardware: the firmware feeds every ARP sender it hears to a Watch, which learns the
// IP -> MAC bindings on the network and raises an alert when one contradicts what it learned - a
// known IP that moves to a new MAC (ARP spoofing), or one MAC that claims several IPs (the signature
// of a host poisoning the whole segment). This is the detection side of the targeted ARP
// man-in-the-middle tool. Host tests cover it (test/test_arpwatch).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::arpwatch {

enum class Alert {
    None,
    MacChanged,   // a known IP is now at a different MAC (its MAC was impersonated, or it changed NIC)
    MultiClaim,   // one MAC now claims several IPs (a host answering for others: poisoning)
};

constexpr int kMaxBindings = 254;  // a whole /24
constexpr int kMultiClaimThreshold = 3;  // a MAC claiming this many IPs is suspicious

struct Binding {
    uint8_t ip[4];
    uint8_t mac[6];
    bool changed;  // its MAC has changed at least once since the watch began
};

class Watch {
public:
    void reset();

    // Feed one (IP, MAC) pair seen in an ARP frame. Updates the table and returns an alert if the
    // pair contradicts what was learned. MacChanged takes precedence over MultiClaim.
    Alert feed(const uint8_t ip[4], const uint8_t mac[6]);

    int bindingCount() const { return count_; }
    const Binding& binding(int i) const;

    // How many distinct IPs the given MAC currently claims in the table.
    int ipsForMac(const uint8_t mac[6]) const;

private:
    Binding table_[kMaxBindings];
    int count_ = 0;
};

}  // namespace mantis::arpwatch
