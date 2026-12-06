// Mantis - WPA handshake and PMKID parsing, and hashcat 22000 export. See mantis_eapol.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_eapol.h"

#include <cstdio>
#include <cstring>

namespace mantis::eapol {

namespace {

// Offsets inside an EAPOL-Key frame, from its first byte (the 802.1X version).
constexpr int kDescType = 4;     // 2 RSN, 254 WPA
constexpr int kKeyInfo = 5;      // 2 bytes, big-endian
constexpr int kReplay = 9;       // 8 bytes
constexpr int kNonce = 17;       // 32 bytes
constexpr int kMic = 81;         // 16 bytes
constexpr int kKeyDataLen = 97;  // 2 bytes, big-endian
constexpr int kKeyData = 99;
constexpr int kMinLen = kKeyData;  // the shortest valid EAPOL-Key frame has no key data

// Key Information bits (in the 16-bit field).
constexpr uint16_t kiVersion = 0x0007;
constexpr uint16_t kiPairwise = 0x0008;
constexpr uint16_t kiInstall = 0x0040;
constexpr uint16_t kiAck = 0x0080;
constexpr uint16_t kiMic = 0x0100;
constexpr uint16_t kiSecure = 0x0200;

bool isZero(const uint8_t* b, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (b[i] != 0) return false;
    }
    return true;
}

// Lower-case hex of `n` bytes into `out` (needs 2*n + 1). Returns characters written.
size_t hex(const uint8_t* b, size_t n, char* out) {
    static const char* d = "0123456789abcdef";
    for (size_t i = 0; i < n; ++i) {
        out[2 * i] = d[b[i] >> 4];
        out[2 * i + 1] = d[b[i] & 0x0F];
    }
    out[2 * n] = '\0';
    return 2 * n;
}

// Look for the RSN PMKID KDE (OUI 00-0F-AC, data type 4) in the key data of M1.
bool findPmkid(const uint8_t* kd, uint16_t len, uint8_t out[16]) {
    uint16_t i = 0;
    while (i + 2 <= len) {
        const uint8_t id = kd[i];
        const uint8_t l = kd[i + 1];
        if (i + 2 + l > len) break;
        if (id == 0xDD && l >= 0x14 && kd[i + 2] == 0x00 && kd[i + 3] == 0x0F && kd[i + 4] == 0xAC &&
            kd[i + 5] == 0x04) {
            if (!isZero(kd + i + 6, 16)) {
                memcpy(out, kd + i + 6, 16);
                return true;
            }
        }
        i = static_cast<uint16_t>(i + 2 + l);
    }
    return false;
}

}  // namespace

KeyFrame parseKey(const uint8_t* eapol, uint16_t len) {
    KeyFrame kf;
    if (eapol == nullptr || len < kMinLen) return kf;
    if (eapol[1] != 0x03) return kf;  // 802.1X type: EAPOL-Key
    const uint8_t desc = eapol[kDescType];
    if (desc != 2 && desc != 254) return kf;  // RSN or WPA key descriptor

    const uint16_t ki = static_cast<uint16_t>((eapol[kKeyInfo] << 8) | eapol[kKeyInfo + 1]);
    if (!(ki & kiPairwise)) return kf;  // only the pairwise 4-way handshake, not group rekey

    const bool ack = ki & kiAck, mic = ki & kiMic, secure = ki & kiSecure;
    if (ack && !mic) kf.message = 1;
    else if (ack && mic) kf.message = 3;
    else if (!ack && mic && !secure) kf.message = 2;
    else if (!ack && mic && secure) kf.message = 4;
    else return kf;

    kf.keyVersion = static_cast<uint8_t>(ki & kiVersion);
    for (int i = 0; i < 8; ++i) kf.replay = (kf.replay << 8) | eapol[kReplay + i];

    uint16_t bodyLen = static_cast<uint16_t>((eapol[2] << 8) | eapol[3]);
    kf.frameLen = static_cast<uint16_t>(4 + bodyLen);
    if (kf.frameLen > len || kf.frameLen < kMinLen) kf.frameLen = len;

    if (kf.message == 1 || kf.message == 2 || kf.message == 3) {
        if (!isZero(eapol + kNonce, 32)) {
            memcpy(kf.nonce, eapol + kNonce, 32);
            kf.hasNonce = true;
        }
    }
    if (kf.message == 2 || kf.message == 3 || kf.message == 4) {
        memcpy(kf.mic, eapol + kMic, 16);
        kf.hasMic = true;
    }
    if (kf.message == 1) {
        const uint16_t kdl = static_cast<uint16_t>((eapol[kKeyDataLen] << 8) | eapol[kKeyDataLen + 1]);
        if (static_cast<uint32_t>(kKeyData) + kdl <= kf.frameLen) {
            kf.hasPmkid = findPmkid(eapol + kKeyData, kdl, kf.pmkid);
        }
    }
    kf.valid = true;
    return kf;
}

// ---- Handshakes -------------------------------------------------------------------------------

void Handshakes::reset() {
    for (auto& r : records_) r.used = false;
    count_ = 0;
}

Handshakes::Record* Handshakes::findOrAdd(const uint8_t* ap, const uint8_t* sta) {
    for (int i = 0; i < count_; ++i) {
        if (records_[i].used && memcmp(records_[i].ap, ap, 6) == 0 && memcmp(records_[i].sta, sta, 6) == 0) {
            return &records_[i];
        }
    }
    if (count_ >= kMaxRecords) return nullptr;
    Record& r = records_[count_++];
    r = Record();
    r.used = true;
    memcpy(r.ap, ap, 6);
    memcpy(r.sta, sta, 6);
    return &r;
}

int Handshakes::add(const uint8_t* ap, const uint8_t* sta, const char* essid, uint8_t channel,
                    const KeyFrame& kf, const uint8_t* frame, uint16_t len) {
    if (!kf.valid) return -1;
    Record* r = findOrAdd(ap, sta);
    if (r == nullptr) return -1;
    r->channel = channel;
    if (kf.keyVersion != 0) r->keyVersion = kf.keyVersion;
    if (essid != nullptr && essid[0] != '\0' && r->essid[0] == '\0') {
        strncpy(r->essid, essid, sizeof(r->essid) - 1);
        r->essid[sizeof(r->essid) - 1] = '\0';
    }

    if (kf.message == 1) {
        if (kf.hasPmkid) {
            memcpy(r->pmkid, kf.pmkid, 16);
            r->hasPmkid = true;
        }
        if (kf.hasNonce) {
            memcpy(r->anonce, kf.nonce, 32);
            r->anonceReplay = kf.replay;
            r->hasAnonce = true;
        }
    } else if (kf.message == 2 && frame != nullptr) {
        uint16_t n = len;
        if (kf.frameLen != 0 && kf.frameLen < n) n = kf.frameLen;
        if (n > kMaxEapol) n = kMaxEapol;
        memcpy(r->eapol, frame, n);
        if (static_cast<int>(n) >= kMic + 16) memset(r->eapol + kMic, 0, 16);  // hashcat wants the MIC zeroed
        r->eapolLen = n;
        memcpy(r->mic, kf.mic, 16);
        r->hasM2 = true;
    }
    return static_cast<int>(r - records_);
}

int Handshakes::crackableCount() const {
    int n = 0;
    for (int i = 0; i < count_; ++i) {
        if (records_[i].used && crackable(records_[i]) && records_[i].essid[0] != '\0') ++n;
    }
    return n;
}

int Handshakes::toHc22000(const Record& r, char* buf, size_t size) {
    if (r.essid[0] == '\0') return 0;  // the ESSID is part of the hash: no point without it
    char ap[13], sta[13], essid[67];
    hex(r.ap, 6, ap);
    hex(r.sta, 6, sta);
    hex(reinterpret_cast<const uint8_t*>(r.essid), strlen(r.essid), essid);

    int lines = 0;
    size_t used = 0;
    if (r.hasPmkid) {
        char pmkid[33];
        hex(r.pmkid, 16, pmkid);
        const int w = snprintf(buf + used, size - used, "WPA*01*%s*%s*%s*%s***\n", pmkid, ap, sta, essid);
        if (w > 0 && static_cast<size_t>(w) < size - used) {
            used += static_cast<size_t>(w);
            ++lines;
        }
    }
    if (r.hasAnonce && r.hasM2) {
        char mic[33], anonce[65], frame[2 * kMaxEapol + 1];
        hex(r.mic, 16, mic);
        hex(r.anonce, 32, anonce);
        hex(r.eapol, r.eapolLen, frame);
        // messagepair 00: ANonce from M1, MIC and EAPOL from M2.
        const int w = snprintf(buf + used, size - used, "WPA*02*%s*%s*%s*%s*%s*%s*00\n", mic, ap, sta, essid,
                               anonce, frame);
        if (w > 0 && static_cast<size_t>(w) < size - used) {
            used += static_cast<size_t>(w);
            ++lines;
        }
    }
    return lines;
}

}  // namespace mantis::eapol
