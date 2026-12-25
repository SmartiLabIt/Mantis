// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "wifi_radio.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include "core/log.h"
#include "hal/hal.h"

namespace mantis::wifiradio {

namespace {

StopFn g_owner = nullptr;
bool g_on = false;
bool g_hooked = false;

// The board's transmit-power cap (WifiDef::maxTxPower). The driver takes it only while Wi-Fi is
// started and falls back to its default when the radio is restarted, so it is applied again each
// time the station or the access-point interface starts.
void applyTxPower() {
    const int8_t cap = hal::board().wifi.maxTxPower;
    if (cap <= 0) return;
    int8_t now = 0;
    if (esp_wifi_get_max_tx_power(&now) == ESP_OK && now <= cap) return;
    if (esp_wifi_set_max_tx_power(cap) == ESP_OK)
        MLOGI("wifi", "transmit power capped at %d.%02d dBm", cap / 4, (cap % 4) * 25);
}

void onInterfaceStart(arduino_event_id_t) { applyTxPower(); }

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
    if (!g_hooked) {  // a tool that switches to access-point mode restarts the interface: cap it too
        WiFi.onEvent(onInterfaceStart, ARDUINO_EVENT_WIFI_STA_START);
        WiFi.onEvent(onInterfaceStart, ARDUINO_EVENT_WIFI_AP_START);
        g_hooked = true;
    }
    WiFi.mode(WIFI_STA);
    applyTxPower();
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

bool selfTest() {
    if (g_on) return true;
    WiFi.persistent(false);
    const bool ok = WiFi.mode(WIFI_STA);
    WiFi.mode(WIFI_OFF);
    return ok;
}

}  // namespace mantis::wifiradio
