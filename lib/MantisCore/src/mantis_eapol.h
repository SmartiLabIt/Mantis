// Mantis - WPA handshake and PMKID parsing, and export in hashcat's 22000 format.
//
// Pure C++, no hardware: the EAPOL sniffer feeds it raw 802.1X frames, the host tests check it
// (test/test_eapol). It reads the EAPOL-Key frames of the WPA 4-way handshake:
//
//   - M1 (from the access point) carries the ANonce, and often an RSN PMKID;
//   - M2 (from the client) carries the SNonce and the MIC over the EAPOL frame.
//
// A PMKID alone (WPA*01), or an ANonce from M1 plus the MIC and EAPOL frame from M2 (WPA*02), is
// what hashcat needs to test a password offline. The ESSID is needed in both cases.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::eapol {

// One parsed 802.1X EAPOL-Key frame (the bytes after the LLC/SNAP of a handshake data frame).
struct KeyFrame {
    bool valid = false;        // a well-formed pairwise EAPOL-Key frame
    uint8_t message = 0;       // 1..4: which of M1-M4; 0 if it is not part of the 4-way handshake
    uint8_t keyVersion = 0;    // 1 WPA (TKIP), 2 WPA2 (CCMP/SHA1), 3 (AES-128-CMAC)
    uint64_t replay = 0;       // key replay counter
    bool hasNonce = false;
    uint8_t nonce[32] = {};    // ANonce (M1/M3) or SNonce (M2)
    bool hasMic = false;
    uint8_t mic[16] = {};
    bool hasPmkid = false;
    uint8_t pmkid[16] = {};
    uint16_t frameLen = 0;     // length of the whole EAPOL frame (4-byte header + body)
};

// Parse an EAPOL frame that starts at its 802.1X version byte. `len` is the bytes available.
KeyFrame parseKey(const uint8_t* eapol, uint16_t len);

// Collects the handshakes and PMKIDs heard, one record per (access point, client).
class Handshakes {
public:
    static constexpr int kMaxRecords = 128;  // distinct (AP, client) handshakes in one run; in PSRAM
    static constexpr int kMaxEapol = 256;  // an EAPOL-Key frame is ~121-155 bytes

    struct Record {
        bool used = false;
        uint8_t ap[6] = {};
        uint8_t sta[6] = {};
        char essid[33] = "";   // empty: not resolved yet (hidden, or not scanned)
        uint8_t channel = 0;
        uint8_t keyVersion = 0;
        // PMKID path (from M1).
        bool hasPmkid = false;
        uint8_t pmkid[16] = {};
        // EAPOL path: ANonce from M1, MIC and EAPOL frame from M2.
        bool hasAnonce = false;
        uint8_t anonce[32] = {};
        uint64_t anonceReplay = 0;
        bool hasM2 = false;
        uint8_t mic[16] = {};
        uint8_t eapol[kMaxEapol] = {};  // the M2 frame, with its MIC field zeroed
        uint16_t eapolLen = 0;
    };

    void reset();
    int count() const { return count_; }
    const Record& at(int i) const { return records_[i]; }

    // Feed one parsed message for (ap, sta). `essid` may be empty. `frame`/`len` are the raw EAPOL
    // frame bytes (kept for M2). Returns the record index, or -1 if the table is full.
    int add(const uint8_t* ap, const uint8_t* sta, const char* essid, uint8_t channel,
            const KeyFrame& kf, const uint8_t* frame, uint16_t len);

    // A record hashcat can use: a PMKID, or a full M1+M2. The ESSID still has to be known to save.
    static bool crackable(const Record& r) { return r.hasPmkid || (r.hasAnonce && r.hasM2); }
    int crackableCount() const;

    // Write the hc22000 line(s) for a record into `buf` (each ends with '\n'). Returns the number
    // of lines (0 if the ESSID is unknown, or nothing crackable yet; 1 or 2 otherwise).
    static int toHc22000(const Record& r, char* buf, size_t size);

private:
    Record* findOrAdd(const uint8_t* ap, const uint8_t* sta);
    Record records_[kMaxRecords];
    int count_ = 0;
};

}  // namespace mantis::eapol
