// Mantis - Pwnagotchi beacon detection. See mantis_pwnagotchi.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_pwnagotchi.h"

#include <cstdio>
#include <cstring>

namespace mantis::pwnagotchi {

namespace {

// 802.11 beacon: 24-byte MAC header, then timestamp (8), beacon interval (2), capabilities (2);
// the tagged parameters (information elements) start at offset 36.
constexpr int kFixed = 36;
constexpr uint8_t kBeacon = 0x80;   // frame control byte 0: version 0, type management, subtype 8
constexpr uint8_t kPwnElement = 222;  // the custom element ID Pwnagotchi advertises in

// Find a top-level "key" and position just after the closing quote of the key.
const char* afterKey(const char* json, const char* key) {
    char token[40];
    const int t = snprintf(token, sizeof(token), "\"%s\"", key);
    if (t <= 0 || t >= static_cast<int>(sizeof(token))) return nullptr;
    const char* p = strstr(json, token);
    if (p == nullptr) return nullptr;
    p += t;
    while (*p == ' ' || *p == ':') ++p;  // skip the whitespace and the ':'
    return p;
}

}  // namespace

bool jsonString(const char* json, const char* key, char* out, int outSize) {
    if (out != nullptr && outSize > 0) out[0] = '\0';
    const char* p = afterKey(json, key);
    if (p == nullptr || *p != '"') return false;
    ++p;  // opening quote of the value
    int o = 0;
    while (*p != '\0' && *p != '"' && o < outSize - 1) {
        if (*p == '\\' && p[1] != '\0') ++p;  // an escape: copy the escaped byte literally
        out[o++] = *p++;
    }
    out[o] = '\0';
    return true;
}

bool jsonUInt(const char* json, const char* key, uint32_t* out) {
    const char* p = afterKey(json, key);
    if (p == nullptr || *p < '0' || *p > '9') return false;
    uint32_t v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + static_cast<uint32_t>(*p - '0');
        ++p;
    }
    *out = v;
    return true;
}

Advert parseBeacon(const uint8_t* frame, uint16_t len) {
    Advert a;
    if (frame == nullptr || len < kFixed || frame[0] != kBeacon) return a;

    // Gather the payload of every ID-222 element into one buffer. Each element begins with a 1-byte
    // chunk index (Pwnagotchi splits a long advertisement over several elements), which we drop;
    // what is left is the JSON text.
    char buf[512];
    int blen = 0;
    bool found = false;
    int i = kFixed;
    while (i + 2 <= len) {
        const uint8_t id = frame[i];
        const uint8_t l = frame[i + 1];
        const int data = i + 2;
        if (data + l > len) break;  // a truncated element: stop
        if (id == kPwnElement && l >= 1) {
            found = true;
            for (int k = 1; k < l && blen < static_cast<int>(sizeof(buf)) - 1; ++k) {
                buf[blen++] = static_cast<char>(frame[data + k]);
            }
        }
        i = data + l;
    }
    if (!found) return a;
    buf[blen] = '\0';

    // A Pwnagotchi advertisement carries these JSON keys; require one so an unrelated ID-222
    // element cannot be mistaken for a unit.
    if (strstr(buf, "\"pwnd_tot\"") == nullptr && strstr(buf, "\"pwnd_run\"") == nullptr &&
        strstr(buf, "\"grid_version\"") == nullptr) {
        return a;
    }

    a.valid = true;
    memcpy(a.mac, frame + 10, 6);
    jsonString(buf, "name", a.name, sizeof(a.name));
    jsonString(buf, "version", a.version, sizeof(a.version));
    a.hasPwndTot = jsonUInt(buf, "pwnd_tot", &a.pwndTot);
    a.hasPwndRun = jsonUInt(buf, "pwnd_run", &a.pwndRun);
    jsonUInt(buf, "uptime", &a.uptime);
    return a;
}

void Peers::reset() {
    for (int i = 0; i < kMax; ++i) peers_[i] = Peer{};
    count_ = 0;
}

int Peers::add(const Advert& a, uint8_t channel, int8_t rssi, uint32_t nowMs) {
    if (!a.valid) return -1;
    int idx = -1;
    for (int i = 0; i < count_; ++i) {
        if (memcmp(peers_[i].mac, a.mac, 6) == 0) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        if (count_ >= kMax) return -1;
        idx = count_++;
        Peer& p = peers_[idx];
        p = Peer{};
        p.used = true;
        memcpy(p.mac, a.mac, 6);
        p.firstSeenMs = nowMs;
    }
    Peer& p = peers_[idx];
    if (a.name[0] != '\0') {
        strncpy(p.name, a.name, sizeof(p.name) - 1);
        p.name[sizeof(p.name) - 1] = '\0';
    }
    if (a.version[0] != '\0') {
        strncpy(p.version, a.version, sizeof(p.version) - 1);
        p.version[sizeof(p.version) - 1] = '\0';
    }
    if (a.hasPwndTot) p.pwndTot = a.pwndTot;
    if (a.hasPwndRun) p.pwndRun = a.pwndRun;
    p.channel = channel;
    p.rssi = rssi;
    p.lastSeenMs = nowMs;
    ++p.adverts;
    return idx;
}

}  // namespace mantis::pwnagotchi
