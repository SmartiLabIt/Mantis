// Mantis - reveal the names of hidden Wi-Fi networks.
//
// Pure C++, no hardware. A hidden access point sends beacons with an empty SSID, but its real name
// still travels in the clear in other management frames: a probe response (the answer to a directed
// probe) and an (re)association request (a client joining the network) both carry the SSID next to
// the access point's BSSID. Watching those frames reveals the name of a hidden network. The host
// tests check it (test/test_hidden).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::hidden {

// What a management frame says: its subtype, the access point's BSSID, and the SSID it carries
// (which is empty for a hidden-network beacon). Only beacon (8), probe response (5) and
// (re)association request (0 / 2) are parsed - the frames that name an access point's network.
struct MgmtInfo {
    bool valid = false;
    uint8_t subtype = 0;
    uint8_t bssid[6] = {};
    char ssid[33] = "";
};

// Parse a management frame from its frame-control byte. `len` is the bytes available.
MgmtInfo parse(const uint8_t* frame, uint16_t len);

// Collects the hidden access points and reveals their names as the naming frames arrive.
class Networks {
public:
    static constexpr int kMax = 24;

    struct Ap {
        uint8_t bssid[6] = {};
        uint8_t channel = 0;
        char ssid[33] = "";   // empty until revealed
        bool revealed = false;
    };

    void reset();
    int count() const { return count_; }
    int revealedCount() const;
    const Ap& at(int i) const { return aps_[i]; }

    // A beacon with an empty SSID: a hidden access point. Returns its index, or -1 if the table is
    // full.
    int seeHidden(const uint8_t* bssid, uint8_t channel);

    // A frame that names an access point (probe response / association request). If that BSSID is a
    // known hidden access point, its name is filled in. Returns the index revealed, or -1.
    int reveal(const uint8_t* bssid, const char* ssid);

private:
    Ap* find(const uint8_t* bssid);
    Ap aps_[kMax];
    int count_ = 0;
};

}  // namespace mantis::hidden
