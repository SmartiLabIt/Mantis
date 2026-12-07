// Mantis - tool "ethscan": port-scan a host over the wired link. See ethscan.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "ethscan.h"

#include <Arduino.h>
#include <IPAddress.h>

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_ports.h"
#include "net/portscan.h"
#include "tools/ethernet/ethernet.h"

namespace mantis {

namespace ethscan {

namespace {

uint16_t g_open[32];
int g_openCount = 0;
uint8_t g_target[4] = {0, 0, 0, 0};

constexpr int32_t kProbeMs = 350;  // how long to wait on one port

void say(char* status, size_t statusSize, const char* s) {
    if (status && statusSize) {
        strncpy(status, s, statusSize - 1);
        status[statusSize - 1] = '\0';
    }
}

bool isZero(const uint8_t ip[4]) { return (ip[0] | ip[1] | ip[2] | ip[3]) == 0; }

}  // namespace

int openCount() { return g_openCount; }
uint16_t openAt(int i) { return (i >= 0 && i < g_openCount) ? g_open[i] : 0; }
const uint8_t* lastTarget() { return g_target; }
void clearPorts() { g_openCount = 0; }

int scanHost(const uint8_t ip[4], char* status, size_t statusSize) {
    if (!ethernet::started() || !ethernet::link().hasIp) {
        say(status, statusSize, "bring the wired link up first");
        return -1;
    }
    if (ip == nullptr || isZero(ip)) {
        say(status, statusSize, "no host to scan");
        return -1;
    }
    for (int i = 0; i < 4; ++i) g_target[i] = ip[i];
    g_openCount = portscan::scanCommon(ip, g_open, (int)(sizeof(g_open) / sizeof(g_open[0])), kProbeMs);
    char msg[48];
    snprintf(msg, sizeof(msg), "%d open port%s on %u.%u.%u.%u", g_openCount,
             g_openCount == 1 ? "" : "s", ip[0], ip[1], ip[2], ip[3]);
    say(status, statusSize, msg);
    MLOGI("ethscan", "scan %u.%u.%u.%u: %d open", ip[0], ip[1], ip[2], ip[3], g_openCount);
    return g_openCount;
}

int scanGateway(char* status, size_t statusSize) {
    if (!ethernet::started() || !ethernet::link().hasIp) {
        say(status, statusSize, "bring the wired link up first");
        return -1;
    }
    return scanHost(ethernet::link().gw, status, statusSize);
}

bool scan(char* status, size_t statusSize) {
    if (!ethernet::started()) {
        if (!ethernet::up(status, statusSize)) return false;  // up() wrote the reason (SD bus, wiring)
    } else {
        ethernet::refresh();
    }
    if (!ethernet::link().hasIp) {
        say(status, statusSize, ethernet::link().linkUp ? "link up, waiting for DHCP" : "no cable / no link");
        return false;
    }
    scanGateway(status, statusSize);
    return true;
}

}  // namespace ethscan

// ---- console ----------------------------------------------------------------------------------

namespace {

void printPorts(Output& out) {
    const int n = ethscan::openCount();
    const uint8_t* t = ethscan::lastTarget();
    out.printf("  %u.%u.%u.%u: %d open port%s\r\n", t[0], t[1], t[2], t[3], n, n == 1 ? "" : "s");
    for (int i = 0; i < n; ++i) {
        const uint16_t p = ethscan::openAt(i);
        out.printf("  %5u  %s\r\n", p, ports::name(p));
    }
}

void cmdEthscan(int argc, const char* const argv[], Output& out, void*) {
    char status[48];
    if (argc < 2) {
        if (ethscan::openCount() > 0 || ethscan::lastTarget()[0]) {
            printPorts(out);
        } else {
            out.println("  'ethscan scan [ip]' port-scans a host on the wire (the gateway by default)");
        }
        return;
    }
    if (equalsIgnoreCase(argv[1], "scan")) {
        int r;
        if (argc >= 3) {
            IPAddress ip;
            if (!ip.fromString(argv[2])) {
                out.println("  bad IP address");
                return;
            }
            if (!ethernet::started() || !ethernet::link().hasIp) {
                out.println("  bring the wired link up first: 'eth up' (unmount the SD card first)");
                return;
            }
            uint8_t b[4] = {ip[0], ip[1], ip[2], ip[3]};
            out.printf("  scanning %s...\r\n", argv[2]);
            r = ethscan::scanHost(b, status, sizeof(status));
        } else {
            out.println("  bringing the link up if needed and scanning the gateway...");
            if (!ethscan::scan(status, sizeof(status))) {
                out.printf("  %s\r\n", status);
                return;
            }
            r = ethscan::openCount();
        }
        out.printf("  %s\r\n", status);
        if (r >= 0) printPorts(out);
    } else {
        out.println("usage: ethscan [scan [ip]]");
    }
}

class EthscanTool : public Tool {
public:
    const char* id() const override { return "ethscan"; }
    const char* title() const override { return "Wired port scan"; }
    ToolCategory category() const override { return ToolCategory::Wired; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }

    void begin(CommandTable& commands) override {
        commands.add({"ethscan", "[scan [ip]]",
                      "Port-scan a host over the wired link (the gateway by default)", cmdEthscan, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::EthscanTool;
MANTIS_TOOL(EthscanTool)
