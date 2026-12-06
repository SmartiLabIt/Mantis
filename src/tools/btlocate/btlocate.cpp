// Mantis - tool "btlocate": find one Bluetooth device by its signal. See btlocate.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "btlocate.h"

#include <Arduino.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "tools/blescan/blescan.h"

namespace mantis {

namespace btlocate {

namespace {

uint8_t g_addr[6] = {};
char g_label[24] = "";
bool g_running = false;
int g_lastRaw = 0;          // most recent raw RSSI, 0 = none
uint32_t g_lastHeard = 0;
float g_smooth = 0;
bool g_have = false;
int8_t g_best = -128;

// Runs in the main loop (the scanner's observer is called from blescan::poll), so no locking.
void onRaw(const uint8_t* addr, uint8_t, int8_t rssi, const uint8_t*, uint8_t) {
    if (memcmp(addr, g_addr, 6) != 0) return;
    g_lastRaw = rssi;
    g_lastHeard = millis();
}

}  // namespace

void start(const uint8_t* addr, const char* label) {
    memcpy(g_addr, addr, 6);
    strncpy(g_label, label ? label : "", sizeof(g_label) - 1);
    g_label[sizeof(g_label) - 1] = '\0';
    g_have = false;
    g_best = -128;
    g_lastRaw = 0;
    g_lastHeard = 0;
    blescan::start();
    blescan::setRawObserver(&onRaw);
    g_running = true;
    MLOGI("btlocate", "following %02X:%02X:%02X:%02X:%02X:%02X (%s)", addr[0], addr[1], addr[2], addr[3], addr[4],
          addr[5], g_label);
}

void stop() {
    if (!g_running) return;
    blescan::setRawObserver(nullptr);
    blescan::stop();
    g_running = false;
}

bool running() { return g_running; }

void poll() {
    if (!g_running) return;
    if (g_lastRaw != 0 && millis() - g_lastHeard < 1500) {
        g_smooth = g_have ? g_smooth + (g_lastRaw - g_smooth) * 0.35f : g_lastRaw;
        g_have = true;
        if (g_lastRaw > g_best) g_best = static_cast<int8_t>(g_lastRaw);
    }
}

int8_t rssi() { return g_have ? static_cast<int8_t>(g_smooth) : 0; }
int8_t best() { return g_best; }
bool heard() { return millis() - g_lastHeard < 1500; }
const char* label() { return g_label; }
const uint8_t* addr() { return g_addr; }

}  // namespace btlocate

namespace {

void cmdBtLocate(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        if (btlocate::running()) {
            out.printf("  following %s: %d dBm, best %d. 'btlocate stop' to end.\r\n", btlocate::label(),
                       btlocate::rssi(), btlocate::best());
        } else {
            out.println("usage: btlocate <address>   (like C3:00:11:22:33:44)");
            out.println("       btlocate stop");
        }
        return;
    }
    if (equalsIgnoreCase(argv[1], "stop")) {
        btlocate::stop();
        out.println("  stopped");
        return;
    }
    unsigned a[6];
    if (sscanf(argv[1], "%x:%x:%x:%x:%x:%x", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) != 6) {
        out.println("  give an address, like C3:00:11:22:33:44");
        return;
    }
    uint8_t addr[6];
    for (int i = 0; i < 6; ++i) addr[i] = static_cast<uint8_t>(a[i]);
    btlocate::start(addr, argv[1]);
    out.printf("  following %s. Walk around; the signal rises as you near it.\r\n", argv[1]);
}

class BtLocateTool : public Tool {
public:
    const char* id() const override { return "btlocate"; }
    const char* title() const override { return "Tag Locate"; }
    ToolCategory category() const override { return ToolCategory::Bluetooth; }
    uint32_t requiredCaps() const override { return hal::CapBle; }

    void begin(CommandTable& commands) override {
        commands.add({"btlocate", "<address> | stop", "Find a Bluetooth device by its signal (passive)", cmdBtLocate,
                      this});
    }
    void loop() override { btlocate::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::BtLocateTool;
MANTIS_TOOL(BtLocateTool)
