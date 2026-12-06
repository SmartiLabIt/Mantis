// Mantis - evil-twin detection: finds access points that impersonate a network by its name.
//
// Pure C++, no hardware: the tool feeds it the access points the Wi-Fi scanner has seen, the host
// tests check it (test/test_eviltwin). An evil twin is a rogue access point that announces the
// same network name (SSID) as a real one to lure devices onto it.
//
// The tell-tale sign is a mismatch between access points that share a name:
//   - OpenTwin:      the same name is offered open by one and protected by another - a fake copy
//                    without the password. High confidence.
//   - Downgrade:     the same name is offered with weaker encryption (WEP/WPA) than its twin.
//   - DuplicateName: the same name on several access points with the same security. Usually a mesh
//                    or repeater, shown for awareness.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::eviltwin {

enum class Reason : uint8_t { OpenTwin, Downgrade, DuplicateName };

// An access point as the scanner sees it. `auth` is an ESP-IDF wifi_auth_mode_t value.
struct Ap {
    uint8_t bssid[6];
    char ssid[33];
    uint8_t auth;
    uint8_t channel;
    int8_t rssi;
    bool wps;
};

struct Finding {
    Reason reason;
    char ssid[33];
    uint8_t count;              // access points sharing this name
    uint8_t suspectBssid[6];   // the weaker / odd one
    uint8_t suspectAuth;
    uint8_t suspectChannel;
    int8_t suspectRssi;
    uint8_t genuineBssid[6];   // a stronger / reference one
    uint8_t genuineAuth;
    uint8_t genuineChannel;
};

// Protection strength of a wifi_auth_mode_t: 0 open, 1 weak (WEP/OWE), 2 WPA, 3 WPA2, 4 WPA3.
int authRank(uint8_t auth);

// A short English phrase for a reason.
const char* reasonText(Reason r);

// Severity, 2 high / 1 medium / 0 low, for colouring and sorting.
int severity(Reason r);

// Group the access points by name and report the suspicious names, most severe first.
// Returns the number of findings written (at most maxOut).
int analyze(const Ap* aps, int n, Finding* out, int maxOut);

}  // namespace mantis::eviltwin
