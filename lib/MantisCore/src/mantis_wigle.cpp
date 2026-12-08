// Mantis - WiGLE CSV formatting for wardriving. See mantis_wigle.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_wigle.h"

#include <cstdio>
#include <cstring>

namespace mantis::wigle {

namespace {

// ESP-IDF wifi_auth_mode_t -> the base capabilities string (without [WPS]/[ESS]).
const char* authBase(uint8_t authMode) {
    switch (authMode) {
        case 0:  return "";                                   // OPEN
        case 1:  return "[WEP]";                               // WEP
        case 2:  return "[WPA-PSK-CCMP+TKIP]";                 // WPA_PSK
        case 3:  return "[WPA2-PSK-CCMP]";                     // WPA2_PSK
        case 4:  return "[WPA-PSK-CCMP+TKIP][WPA2-PSK-CCMP]";  // WPA_WPA2_PSK
        case 5:  return "[WPA2-EAP-CCMP]";                     // WPA2_ENTERPRISE
        case 6:  return "[WPA3-SAE-CCMP]";                     // WPA3_PSK
        case 7:  return "[WPA2-PSK-CCMP][WPA3-SAE-CCMP]";      // WPA2_WPA3_PSK
        case 8:  return "[WAPI-PSK]";                          // WAPI_PSK
        case 9:  return "[OWE]";                               // OWE
        default: return "";
    }
}

// Signed decimal degrees with six decimals, without relying on %f: "-12.792165".
void fmtCoord(char* b, size_t n, double v) {
    const char* sign = (v < 0) ? "-" : "";
    const double a = (v < 0) ? -v : v;
    long deg = static_cast<long>(a);
    long frac = static_cast<long>((a - static_cast<double>(deg)) * 1000000.0 + 0.5);
    if (frac >= 1000000) {
        frac -= 1000000;
        ++deg;
    }
    snprintf(b, n, "%s%ld.%06ld", sign, deg, frac);
}

// CSV-escape the SSID: quote it (and double its quotes) only when it holds a comma or a quote.
void escapeSsid(char* out, size_t n, const char* ssid) {
    if (n == 0) return;
    bool quote = false;
    for (const char* p = ssid; *p; ++p)
        if (*p == ',' || *p == '"') {
            quote = true;
            break;
        }
    size_t j = 0;
    if (!quote) {
        snprintf(out, n, "%s", ssid);
        return;
    }
    if (j < n - 1) out[j++] = '"';
    for (const char* p = ssid; *p; ++p) {
        if (*p == '"') {
            if (j < n - 2) out[j++] = '"';  // double it
        }
        if (j < n - 1) out[j++] = *p;
    }
    if (j < n - 1) out[j++] = '"';
    out[j] = '\0';
}

}  // namespace

void capabilities(uint8_t authMode, bool wps, char* buf, size_t n) {
    snprintf(buf, n, "%s%s[ESS]", authBase(authMode), wps ? "[WPS]" : "");
}

int header(char* buf, size_t n) {
    const int w = snprintf(
        buf, n,
        "WigleWifi-1.4,appRelease=Mantis,model=ESP32,release=1.0,device=Mantis,display=,board=ESP32,"
        "brand=SmartiLab\r\n"
        "MAC,SSID,AuthMode,FirstSeen,Channel,RSSI,CurrentLatitude,CurrentLongitude,AltitudeMeters,"
        "AccuracyMeters,Type\r\n");
    if (w < 0 || static_cast<size_t>(w) >= n) return -1;
    return w;
}

int row(char* buf, size_t n, const uint8_t bssid[6], const char* ssid, const char* capabilities,
        const char* firstSeen, int channel, int rssi, double lat, double lon, int altM, int accuracyM) {
    char mac[18];
    snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", bssid[0], bssid[1], bssid[2], bssid[3],
             bssid[4], bssid[5]);
    char ssidEsc[70];
    escapeSsid(ssidEsc, sizeof(ssidEsc), ssid ? ssid : "");
    char latStr[16];
    char lonStr[16];
    fmtCoord(latStr, sizeof(latStr), lat);
    fmtCoord(lonStr, sizeof(lonStr), lon);

    const int w = snprintf(buf, n, "%s,%s,%s,%s,%d,%d,%s,%s,%d,%d,WIFI\r\n", mac, ssidEsc,
                           capabilities ? capabilities : "[ESS]", firstSeen ? firstSeen : "", channel,
                           rssi, latStr, lonStr, altM, accuracyM);
    if (w < 0 || static_cast<size_t>(w) >= n) return -1;
    return w;
}

}  // namespace mantis::wigle
