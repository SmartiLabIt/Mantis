// Mantis - detection of Pwnagotchi devices from their Wi-Fi advertisement beacons.
//
// Pure C++, no hardware: the beacon sniffer feeds it raw 802.11 management frames, the host tests
// check it (test/test_pwnagotchi).
//
// A Pwnagotchi announces itself to other units with ordinary beacon frames that carry a custom
// information element, ID 222 (0xDE), whose payload is a JSON object with the unit's name, version
// and how many WPA handshakes it has captured ("pwnd_tot", "pwnd_run"). The beacon is not tied to
// any real network; it is the unit telling the world it is there and hunting. Reading these beacons
// tells you a handshake-capturing device is nearby.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::pwnagotchi {

// One parsed Pwnagotchi advertisement beacon.
struct Advert {
    bool valid = false;         // a Pwnagotchi advertisement was recognised
    uint8_t mac[6] = {};        // the beacon's source address (addr2)
    char name[33] = "";         // the unit's name
    char version[24] = "";      // the pwnagotchi version
    bool hasPwndTot = false;
    uint32_t pwndTot = 0;       // handshakes captured in the unit's whole life
    bool hasPwndRun = false;
    uint32_t pwndRun = 0;       // handshakes captured in the current session
    uint32_t uptime = 0;        // seconds, if present
};

// Parse an 802.11 beacon management frame, starting at its frame-control byte. `len` is the bytes
// available (with or without the trailing FCS). Returns an Advert; valid is false if the frame is
// not a Pwnagotchi advertisement.
Advert parseBeacon(const uint8_t* frame, uint16_t len);

// Read a value from a (null-terminated) JSON object by key. No allocation, no nesting: they find
// the first "key" at the top level and read the value that follows. Exposed for the host tests.
bool jsonString(const char* json, const char* key, char* out, int outSize);
bool jsonUInt(const char* json, const char* key, uint32_t* out);

// Collects the Pwnagotchi units heard, one record per source address.
class Peers {
public:
    static constexpr int kMax = 16;

    struct Peer {
        bool used = false;
        uint8_t mac[6] = {};
        char name[33] = "";
        char version[24] = "";
        uint32_t pwndTot = 0;
        uint32_t pwndRun = 0;
        uint8_t channel = 0;
        int8_t rssi = 0;
        uint32_t adverts = 0;      // beacons heard from this unit
        uint32_t firstSeenMs = 0;
        uint32_t lastSeenMs = 0;
    };

    void reset();
    int count() const { return count_; }
    const Peer& at(int i) const { return peers_[i]; }

    // Record an advertisement. `channel`, `rssi` and `nowMs` come from the device. Returns the
    // record index, or -1 if the advert is invalid or the table is full.
    int add(const Advert& a, uint8_t channel, int8_t rssi, uint32_t nowMs);

private:
    Peer peers_[kMax];
    int count_ = 0;
};

}  // namespace mantis::pwnagotchi
