// Mantis - hidden-SSID reveal. See mantis_hidden.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_hidden.h"

#include <cstring>

namespace mantis::hidden {

namespace {

// Offset of the tagged parameters (where the SSID element lives) after the 24-byte header, by
// subtype: beacon(8)/probe response(5) have timestamp+interval+capability (12); association
// request(0) has capability+listen interval (4); reassociation request(2) adds the current AP (10).
int taggedOffset(uint8_t subtype) {
    switch (subtype) {
        case 8:
        case 5:
            return 36;
        case 0:
            return 28;
        case 2:
            return 34;
        default:
            return -1;
    }
}

}  // namespace

MgmtInfo parse(const uint8_t* frame, uint16_t len) {
    MgmtInfo m;
    if (frame == nullptr || len < 24) return m;
    if ((frame[0] & 0x0C) != 0x00) return m;  // type must be management (bits 2-3 == 00)
    const uint8_t subtype = static_cast<uint8_t>(frame[0] >> 4);
    const int off = taggedOffset(subtype);
    if (off < 0 || len < off) return m;

    m.subtype = subtype;
    memcpy(m.bssid, frame + 16, 6);  // addr3 is the BSSID in these frames
    m.valid = true;

    // Walk the tagged parameters for the SSID element (id 0).
    int i = off;
    while (i + 2 <= len) {
        const uint8_t id = frame[i];
        const uint8_t l = frame[i + 1];
        if (i + 2 + l > len) break;
        if (id == 0) {  // SSID
            const uint8_t n = l > 32 ? 32 : l;
            memcpy(m.ssid, frame + i + 2, n);
            m.ssid[n] = '\0';
            break;
        }
        i += 2 + l;
    }
    return m;
}

void Networks::reset() {
    for (int i = 0; i < kMax; ++i) aps_[i] = Ap{};
    count_ = 0;
}

int Networks::revealedCount() const {
    int n = 0;
    for (int i = 0; i < count_; ++i) {
        if (aps_[i].revealed) ++n;
    }
    return n;
}

Networks::Ap* Networks::find(const uint8_t* bssid) {
    for (int i = 0; i < count_; ++i) {
        if (memcmp(aps_[i].bssid, bssid, 6) == 0) return &aps_[i];
    }
    return nullptr;
}

int Networks::seeHidden(const uint8_t* bssid, uint8_t channel) {
    Ap* a = find(bssid);
    if (a != nullptr) {
        if (channel != 0) a->channel = channel;
        return static_cast<int>(a - aps_);
    }
    if (count_ >= kMax) return -1;
    const int idx = count_++;
    aps_[idx] = Ap{};
    memcpy(aps_[idx].bssid, bssid, 6);
    aps_[idx].channel = channel;
    return idx;
}

int Networks::reveal(const uint8_t* bssid, const char* ssid) {
    if (ssid == nullptr || ssid[0] == '\0') return -1;
    Ap* a = find(bssid);
    if (a == nullptr) return -1;  // only reveal access points already known to be hidden
    strncpy(a->ssid, ssid, sizeof(a->ssid) - 1);
    a->ssid[sizeof(a->ssid) - 1] = '\0';
    a->revealed = true;
    return static_cast<int>(a - aps_);
}

}  // namespace mantis::hidden
