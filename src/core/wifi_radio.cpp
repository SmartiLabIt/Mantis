// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "wifi_radio.h"

#include <Arduino.h>
#include <WiFi.h>

namespace mantis::wifiradio {

namespace {

StopFn g_owner = nullptr;
bool g_on = false;

}  // namespace

void claim(StopFn stop) {
    if (g_owner != nullptr && g_owner != stop) {
        const StopFn previous = g_owner;
        g_owner = nullptr;  // its release() is then a no-op: the radio stays on for us
        previous();
    }
    g_owner = stop;
    if (g_on) return;
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
#if CONFIG_SOC_WIFI_SUPPORT_5G
    WiFi.setBandMode(WIFI_BAND_MODE_AUTO);  // 2.4 and 5 GHz
#endif
    g_on = true;
}

void release(StopFn stop) {
    if (g_owner != stop) return;
    g_owner = nullptr;
    if (!g_on) return;
    WiFi.mode(WIFI_OFF);
    g_on = false;
}

}  // namespace mantis::wifiradio
