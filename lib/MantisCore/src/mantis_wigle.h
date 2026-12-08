// Mantis - WiGLE CSV formatting for wardriving: tag each Wi-Fi access point with a GPS position.
//
// Pure C++, no hardware. The wardriving tool pairs the Wi-Fi scanner's access points with the GPS
// fix and writes them as a WigleWifi-1.4 CSV on the SD card, which WiGLE and other maps import. This
// turns an access point plus a position into a CSV row and builds the file header; the tool supplies
// the access-point fields (from wifiscan) and the position (from the GPS). Host tests: test/test_wigle.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::wigle {

// The WiGLE / Android capabilities string for an ESP-IDF wifi_auth_mode_t, with [WPS] when `wps` and
// a trailing [ESS], e.g. "[WPA2-PSK-CCMP][WPS][ESS]" or "[ESS]" for an open network. Always writes a
// NUL-terminated string into `buf`.
void capabilities(uint8_t authMode, bool wps, char* buf, size_t n);

// The two-line WigleWifi-1.4 preamble and column header (ending with a newline). Returns the number
// of characters written (excluding the NUL), or -1 if it does not fit.
int header(char* buf, size_t n);

// One observation row (ending with a newline), in the column order of the header:
//   MAC,SSID,AuthMode,FirstSeen,Channel,RSSI,CurrentLatitude,CurrentLongitude,AltitudeMeters,
//   AccuracyMeters,Type
// `firstSeen` is a timestamp like "2026-12-08 18:30:09". The SSID is wrapped in double quotes (and
// its quotes doubled) when it contains a comma or a quote. Returns characters written (excluding the
// NUL), or -1 if it does not fit.
int row(char* buf, size_t n, const uint8_t bssid[6], const char* ssid, const char* capabilities,
        const char* firstSeen, int channel, int rssi, double lat, double lon, int altM, int accuracyM);

}  // namespace mantis::wigle
