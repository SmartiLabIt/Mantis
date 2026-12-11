// Mantis - raw layer-2 access to the wired link. See ethl2.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "net/ethl2.h"

#include <Arduino.h>
#include <ETH.h>
#include <esp_eth.h>
#include <esp_netif.h>

#include <cstdlib>

namespace mantis::ethl2 {

namespace {

volatile TapFn g_cb = nullptr;
void* g_ctx = nullptr;
bool g_installed = false;

// Our input hook: shown every received frame. The buffer is ours to dispose of - hand it to the
// stack (which frees it) on Pass, or free it ourselves on Consume.
esp_err_t inputHook(esp_eth_handle_t hdl, uint8_t* buffer, uint32_t length, void* priv) {
    (void)hdl;
    (void)priv;
    Action action = Action::Pass;
    const TapFn cb = g_cb;
    if (cb) action = cb(buffer, length, g_ctx);
    if (action == Action::Pass) {
        return esp_netif_receive(ETH.netif(), buffer, length, nullptr);  // takes ownership, frees it
    }
    free(buffer);
    return ESP_OK;
}

}  // namespace

bool begin() {
    if (g_installed) return true;
    if (ETH.handle() == nullptr || ETH.netif() == nullptr) return false;
    if (esp_eth_update_input_path(ETH.handle(), inputHook, nullptr) != ESP_OK) return false;
    g_installed = true;
    return true;
}

void reset() {
    g_installed = false;
    g_cb = nullptr;
    g_ctx = nullptr;
}

void setTap(TapFn cb, void* ctx) {
    g_ctx = ctx;
    g_cb = cb;
}

bool send(const uint8_t* frame, size_t len) {
    if (ETH.handle() == nullptr || frame == nullptr || len == 0) return false;
    return esp_eth_transmit(ETH.handle(), const_cast<uint8_t*>(frame), len) == ESP_OK;
}

bool setPromiscuous(bool on) {
    if (ETH.handle() == nullptr) return false;
    bool v = on;
    return esp_eth_ioctl(ETH.handle(), ETH_CMD_S_PROMISCUOUS, &v) == ESP_OK;
}

}  // namespace mantis::ethl2
