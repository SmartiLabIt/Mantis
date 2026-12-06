// Mantis - evil-twin detection. See mantis_eviltwin.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_eviltwin.h"

#include <cstring>

namespace mantis::eviltwin {

int authRank(uint8_t auth) {
    switch (auth) {
        case 0: return 0;   // WIFI_AUTH_OPEN
        case 9: return 1;   // WIFI_AUTH_OWE (open, encrypted, no password)
        case 1: return 1;   // WIFI_AUTH_WEP
        case 2: return 2;   // WIFI_AUTH_WPA_PSK
        case 13: return 2;  // WIFI_AUTH_WPA_ENTERPRISE
        case 3: return 3;   // WIFI_AUTH_WPA2_PSK
        case 4: return 3;   // WIFI_AUTH_WPA_WPA2_PSK
        case 5: return 3;   // WIFI_AUTH_WPA2_ENTERPRISE
        case 7: return 3;   // WIFI_AUTH_WPA2_WPA3_PSK (transition)
        case 8: return 3;   // WIFI_AUTH_WAPI_PSK
        case 12: return 3;  // WIFI_AUTH_WPA2_WPA3_ENTERPRISE
        case 6: return 4;   // WIFI_AUTH_WPA3_PSK
        case 10: return 4;  // WIFI_AUTH_WPA3_ENT_192
        case 11: return 4;  // WIFI_AUTH_WPA3_ENTERPRISE
        default: return 3;
    }
}

const char* reasonText(Reason r) {
    switch (r) {
        case Reason::OpenTwin: return "Open copy of a protected network";
        case Reason::Downgrade: return "Weaker security than its twin";
        case Reason::DuplicateName: return "Several access points share this name";
    }
    return "?";
}

int severity(Reason r) {
    switch (r) {
        case Reason::OpenTwin: return 2;
        case Reason::Downgrade: return 1;
        case Reason::DuplicateName: return 0;
    }
    return 0;
}

namespace {

void fillRef(const Ap& a, uint8_t* bssid, uint8_t& auth, uint8_t& ch) {
    memcpy(bssid, a.bssid, 6);
    auth = a.auth;
    ch = a.channel;
}

}  // namespace

int analyze(const Ap* aps, int n, Finding* out, int maxOut) {
    int found = 0;
    for (int i = 0; i < n && found < maxOut; ++i) {
        if (aps[i].ssid[0] == '\0') continue;  // hidden networks have no name to copy
        bool firstOfName = true;
        for (int j = 0; j < i; ++j) {
            if (aps[j].ssid[0] != '\0' && strcmp(aps[j].ssid, aps[i].ssid) == 0) {
                firstOfName = false;
                break;
            }
        }
        if (!firstOfName) continue;

        // Walk the group that shares this name.
        int count = 0, weak = -1, strong = -1, top1 = -1, top2 = -1;
        for (int j = 0; j < n; ++j) {
            if (strcmp(aps[j].ssid, aps[i].ssid) != 0) continue;
            ++count;
            const int rank = authRank(aps[j].auth);
            if (weak < 0 || rank < authRank(aps[weak].auth) ||
                (rank == authRank(aps[weak].auth) && aps[j].rssi > aps[weak].rssi)) {
                weak = j;
            }
            if (strong < 0 || rank > authRank(aps[strong].auth) ||
                (rank == authRank(aps[strong].auth) && aps[j].rssi > aps[strong].rssi)) {
                strong = j;
            }
            if (top1 < 0 || aps[j].rssi > aps[top1].rssi) {
                top2 = top1;
                top1 = j;
            } else if (top2 < 0 || aps[j].rssi > aps[top2].rssi) {
                top2 = j;
            }
        }
        if (count < 2) continue;

        const int minRank = authRank(aps[weak].auth);
        const int maxRank = authRank(aps[strong].auth);
        Reason reason;
        int suspect, genuine;
        if (minRank == 0 && maxRank >= 2) {
            reason = Reason::OpenTwin;
            suspect = weak;
            genuine = strong;
        } else if (minRank >= 1 && minRank <= 2 && maxRank >= 3) {
            reason = Reason::Downgrade;
            suspect = weak;
            genuine = strong;
        } else {
            reason = Reason::DuplicateName;
            suspect = top1;
            genuine = top2 >= 0 ? top2 : top1;
        }

        Finding& f = out[found++];
        f.reason = reason;
        memcpy(f.ssid, aps[i].ssid, sizeof(f.ssid));
        f.count = static_cast<uint8_t>(count);
        fillRef(aps[suspect], f.suspectBssid, f.suspectAuth, f.suspectChannel);
        f.suspectRssi = aps[suspect].rssi;
        fillRef(aps[genuine], f.genuineBssid, f.genuineAuth, f.genuineChannel);
    }

    // Most severe first; among equals, the ones with more access points first.
    for (int a = 0; a < found - 1; ++a) {
        for (int b = a + 1; b < found; ++b) {
            const int sa = severity(out[a].reason), sb = severity(out[b].reason);
            if (sb > sa || (sb == sa && out[b].count > out[a].count)) {
                Finding t = out[a];
                out[a] = out[b];
                out[b] = t;
            }
        }
    }
    return found;
}

}  // namespace mantis::eviltwin
