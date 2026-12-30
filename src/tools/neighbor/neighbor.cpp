// Mantis - LLDP/CDP neighbour discovery. See neighbor.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "neighbor.h"

#include <Arduino.h>
#include <ETH.h>
#include <freertos/FreeRTOS.h>

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "net/ethl2.h"
#include "tools/ethernet/ethernet.h"
#include "tools/link/link.h"  // when the W5500 is on the C5, the master listens there over the link

namespace mantis {

namespace neighbor {

namespace {

lldp::Neighbour g_n;
volatile bool g_has = false;
volatile bool g_running = false;
char g_problem[40] = "";  // why the C5 could not start the watch (master side)
volatile uint32_t g_lastMs = 0;
volatile uint32_t g_seen = 0;
uint8_t g_ourMac[6] = {};
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

bool isBroadcast(const uint8_t* m) {
    return (m[0] & m[1] & m[2] & m[3] & m[4] & m[5]) == 0xFF;
}

ethl2::Action tap(uint8_t* frame, uint32_t len, void*) {
    if (!g_running || len < 14) return ethl2::Action::Pass;
    g_seen = g_seen + 1;  // confirms promiscuous capture is bringing frames in
    const uint16_t ethertype = (uint16_t)((frame[12] << 8) | frame[13]);
    lldp::Neighbour tmp;
    bool got = false;
    if (ethertype == lldp::kEtherTypeLldp) {
        got = lldp::parseLldp(frame + 14, len - 14, tmp);
    } else if (lldp::isCdpDest(frame)) {
        got = lldp::parseCdp(frame, len, tmp);
    } else {
        // Promiscuous brought in frames that are not ours: pass our own and broadcast to the stack,
        // drop the rest so the normal networking is not flooded.
        if (memcmp(frame, g_ourMac, 6) == 0 || isBroadcast(frame)) return ethl2::Action::Pass;
        return ethl2::Action::Consume;
    }
    if (got) {
        portENTER_CRITICAL(&g_mux);
        g_n = tmp;
        g_has = true;
        g_lastMs = millis();
        portEXIT_CRITICAL(&g_mux);
    }
    return ethl2::Action::Consume;  // the stack does not need LLDP/CDP
}

}  // namespace

bool running() { return g_running; }

void failed(const char* why) {
    strncpy(g_problem, why ? why : "", sizeof(g_problem) - 1);
    g_problem[sizeof(g_problem) - 1] = '\0';
    g_running = false;
}
const char* problem() { return g_problem; }
bool has() { return g_has; }
const lldp::Neighbour& get() { return g_n; }
uint32_t ageMs() { return g_has ? (millis() - g_lastMs) : 0; }
uint32_t framesSeen() { return g_seen; }

void ingestSnapshot(uint32_t framesSeen, bool has, const lldp::Neighbour& n) {
    portENTER_CRITICAL(&g_mux);
    g_seen = framesSeen;
    g_has = has;
    if (has) g_n = n;
    g_lastMs = millis();
    portEXIT_CRITICAL(&g_mux);
}

void start(char* status, size_t statusSize) {
    g_problem[0] = '\0';
    if (c5::available()) {  // the W5500 is on the C5: listen there; the C5 streams snapshots to us
        c5::neighborStart();
        g_running = true;
        g_has = false;
        g_seen = 0;
        if (status && statusSize) strncpy(status, "listening for LLDP / CDP", statusSize - 1);
        return;
    }
    if (!ethernet::started() || !ethernet::link().hasIp) {
        if (status && statusSize) strncpy(status, "bring the wired link up first", statusSize - 1);
        return;
    }
    if (!ethl2::begin()) {
        if (status && statusSize) strncpy(status, "raw L2 not ready", statusSize - 1);
        return;
    }
    ETH.macAddress(g_ourMac);
    g_seen = 0;
    g_running = true;
    ethl2::setPromiscuous(true);  // let the LLDP/CDP multicast reach us
    ethl2::setTap(&tap, nullptr);
    if (status && statusSize) strncpy(status, "listening for LLDP / CDP", statusSize - 1);
    MLOGI("lldp", "listening");
}

void stop() {
    if (c5::available()) {  // the W5500 is on the C5: stop listening there
        c5::neighborStop();
        g_running = false;
        return;
    }
    g_running = false;
    ethl2::setTap(nullptr, nullptr);
    ethl2::setPromiscuous(false);
    MLOGI("lldp", "stopped");
}

}  // namespace neighbor

// ---- console ----------------------------------------------------------------------------------

namespace {

void printNeighbour(Output& out) {
    const lldp::Neighbour& n = neighbor::get();
    out.printf("  %s neighbour\r\n", n.protocol);
    if (n.name[0]) out.printf("  switch   %s\r\n", n.name);
    if (n.chassis[0]) out.printf("  chassis  %s\r\n", n.chassis);
    if (n.port[0]) out.printf("  port     %s\r\n", n.port);
    if (n.vlan) out.printf("  VLAN     %u\r\n", n.vlan);
    if (n.mgmtIp[0] | n.mgmtIp[1] | n.mgmtIp[2] | n.mgmtIp[3])
        out.printf("  mgmt IP  %u.%u.%u.%u\r\n", n.mgmtIp[0], n.mgmtIp[1], n.mgmtIp[2], n.mgmtIp[3]);
    if (n.platform[0]) out.printf("  platform %s\r\n", n.platform);
}

void cmdLldp(int argc, const char* const argv[], Output& out, void*) {
    char status[48];
    if (argc >= 2 && equalsIgnoreCase(argv[1], "stop")) {
        neighbor::stop();
        out.println("  stopped");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "start")) {
        if (!c5::available() && (!ethernet::started() || !ethernet::link().hasIp)) {  // the C5 brings its own up
            out.println("  bring the wired link up first: 'eth up' (unmount the SD card first)");
            return;
        }
        neighbor::start(status, sizeof(status));
        out.printf("  %s\r\n", status);
        return;
    }
    // status
    if (neighbor::has()) {
        printNeighbour(out);
    } else if (neighbor::running()) {
        out.printf("  listening (%lu frames seen) - a switch sends LLDP/CDP about every 30 s\r\n",
                   (unsigned long)neighbor::framesSeen());
    } else {
        out.println("  'lldp start' listens for the switch you are plugged into (LLDP/CDP)");
    }
}

class LldpTool : public Tool {
public:
    const char* id() const override { return "lldp"; }
    const char* title() const override { return "Neighbor"; }
    ToolCategory category() const override { return ToolCategory::Wired; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }

    void begin(CommandTable& commands) override {
        commands.add({"lldp", "[start | stop]", "Which switch and port you are on (LLDP/CDP, passive)",
                      cmdLldp, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::LldpTool;
MANTIS_TOOL(LldpTool)
