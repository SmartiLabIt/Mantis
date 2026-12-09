// Mantis - tool "honeypot": a decoy access point that logs who connects.
// Command: honeypot. Guide: docs/tools/honeypot.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "honeypot.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "hal/hal.h"
#include "tools/link/link.h"

namespace mantis {

namespace honeypot {

namespace {

constexpr int kMaxClients = 32;

struct Event {
    uint8_t mac[6];
    bool connected;
};

Client g_clients[kMaxClients];
int g_count = 0;
bool g_running = false;
bool g_remote = false;  // the C5 runs the decoy; clients arrive through ingest()
char g_ssid[16] = "";
QueueHandle_t g_queue = nullptr;

void onApEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
    if (g_queue == nullptr) return;
    Event e;
    if (event == ARDUINO_EVENT_WIFI_AP_STACONNECTED) {
        memcpy(e.mac, info.wifi_ap_staconnected.mac, 6);
        e.connected = true;
    } else if (event == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) {
        memcpy(e.mac, info.wifi_ap_stadisconnected.mac, 6);
        e.connected = false;
    } else {
        return;
    }
    xQueueSend(g_queue, &e, 0);
}

Client* slotFor(const uint8_t* mac) {
    for (int i = 0; i < g_count; ++i) {
        if (memcmp(g_clients[i].mac, mac, 6) == 0) return &g_clients[i];
    }
    if (g_count < kMaxClients) {
        Client* c = &g_clients[g_count++];
        memset(c, 0, sizeof(*c));
        memcpy(c->mac, mac, 6);
        c->firstSeen = millis();
        return c;
    }
    return nullptr;
}

void merge(const Event& e) {
    Client* c = slotFor(e.mac);
    if (c == nullptr) return;
    c->lastSeen = millis();
    c->online = e.connected;
    if (e.connected) {
        ++c->connects;
        MLOGW("honeypot", "a device joined: %02X:%02X:%02X:%02X:%02X:%02X", e.mac[0], e.mac[1], e.mac[2], e.mac[3],
              e.mac[4], e.mac[5]);
    }
}

}  // namespace

void start() {
    if (g_running) return;
    if (c5::available()) {  // the C5 holds the radio: run the decoy there, show its clients here
        clear();
        g_remote = true;
        g_running = true;
        g_ssid[0] = '\0';
        c5::honeypotStart();
        MLOGI("honeypot", "decoy running on the C5");
        return;
    }
    if (g_queue == nullptr) g_queue = xQueueCreate(16, sizeof(Event));
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(g_ssid, sizeof(g_ssid), "Mantis-%02X%02X", mac[4], mac[5]);
    wifiradio::claim(&stop);
    WiFi.mode(WIFI_AP);  // the arbiter leaves it in station mode; the decoy needs AP mode
    WiFi.onEvent(onApEvent, ARDUINO_EVENT_WIFI_AP_STACONNECTED);
    WiFi.onEvent(onApEvent, ARDUINO_EVENT_WIFI_AP_STADISCONNECTED);
    WiFi.softAP(g_ssid);  // open, its own name - not a copy of any real network
    g_running = true;
    MLOGI("honeypot", "decoy \"%s\" is up; logging who connects", g_ssid);
}

void stop() {
    if (!g_running) return;
    if (g_remote) {
        c5::honeypotStop();
        g_remote = false;
        g_running = false;
        for (int i = 0; i < g_count; ++i) g_clients[i].online = false;
        return;
    }
    WiFi.softAPdisconnect(true);
    g_running = false;
    for (int i = 0; i < g_count; ++i) g_clients[i].online = false;
    wifiradio::release(&stop);
    MLOGI("honeypot", "decoy down: %d device(s) logged", g_count);
}

bool running() { return g_running; }

void poll() {
    if (g_remote) return;  // the C5's clients arrive over the link, not from a local event queue
    if (g_queue == nullptr) return;
    Event e;
    for (int i = 0; i < 8 && xQueueReceive(g_queue, &e, 0) == pdTRUE; ++i) merge(e);
}

const char* ssid() { return g_ssid; }
int count() { return g_count; }
const Client& at(int index) { return g_clients[index]; }
void clear() { g_count = 0; }

void ingest(const uint8_t* mac, uint32_t connects, bool online) {
    Client* c = slotFor(mac);
    if (c == nullptr) return;
    c->connects = connects;
    c->online = online;
    c->lastSeen = millis();
}

void remoteSsid(const char* s) {
    strncpy(g_ssid, s, sizeof(g_ssid) - 1);
    g_ssid[sizeof(g_ssid) - 1] = '\0';
}

}  // namespace honeypot

namespace {

void printStatus(Output& out) {
    out.printf("  %s", honeypot::running() ? "running" : "stopped");
    if (honeypot::running()) out.printf(", decoy \"%s\" (open, its own name)", honeypot::ssid());
    out.printf(", %d device(s) logged\r\n", honeypot::count());
    for (int i = 0; i < honeypot::count(); ++i) {
        const honeypot::Client& c = honeypot::at(i);
        out.printf("  %02X:%02X:%02X:%02X:%02X:%02X  %lu connect%s  %s\r\n", c.mac[0], c.mac[1], c.mac[2], c.mac[3],
                   c.mac[4], c.mac[5], static_cast<unsigned long>(c.connects), c.connects == 1 ? "" : "s",
                   c.online ? "online" : "left");
    }
}

void cmdHoneypot(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printStatus(out);
        if (!honeypot::running()) out.println("  'honeypot start' puts up a decoy access point");
        return;
    }
    if (equalsIgnoreCase(argv[1], "start")) {
        honeypot::start();
        out.printf("  decoy \"%s\" is up. It logs who connects; it serves no page and asks nothing.\r\n",
                   honeypot::ssid());
    } else if (equalsIgnoreCase(argv[1], "stop")) {
        honeypot::stop();
        printStatus(out);
    } else if (equalsIgnoreCase(argv[1], "clear")) {
        honeypot::clear();
        out.println("  log cleared");
    } else {
        out.println("usage: honeypot [start | stop | clear]");
    }
}

class HoneypotTool : public Tool {
public:
    const char* id() const override { return "honeypot"; }
    const char* title() const override { return "Honeypot"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        commands.add({"honeypot", "[start | stop | clear]",
                      "A decoy access point (its own name) that logs who connects", cmdHoneypot, this});
    }
    void loop() override { honeypot::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::HoneypotTool;
MANTIS_TOOL(HoneypotTool)
