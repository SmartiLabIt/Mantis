// Mantis - tool "ethhosts": ARP sweep of the wired subnet. See ethhosts.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "ethhosts.h"

#include <Arduino.h>
#include <ETH.h>

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "core/worker.h"
#include "hal/hal.h"
#include "mantis_arp.h"
#include "net/ethl2.h"
#include "tools/ethernet/ethernet.h"
#include "tools/link/link.h"  // when the W5500 is on the C5, the master sweeps there over the link

namespace mantis {

namespace ethhosts {

namespace {

constexpr int kMaxHosts = 64;
constexpr uint32_t kMaxSweep = 1024;  // cap the probes on a big subnet
constexpr uint32_t kSettleMs = 1500;  // wait for the last replies after the sweep

Host g_hosts[kMaxHosts];
volatile int g_count = 0;
volatile bool g_capturing = false;

uint8_t g_ourMac[6] = {};
uint32_t g_ourIp = 0, g_net = 0, g_bcast = 0;

uint32_t ip32(const uint8_t ip[4]) {
    return ((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) | ((uint32_t)ip[2] << 8) | ip[3];
}
void toBytes(uint32_t v, uint8_t out[4]) {
    out[0] = v >> 24;
    out[1] = v >> 16;
    out[2] = v >> 8;
    out[3] = v;
}

void say(char* status, size_t statusSize, const char* s) {
    if (status && statusSize) {
        strncpy(status, s, statusSize - 1);
        status[statusSize - 1] = '\0';
    }
}

// Record a host (by IP) seen in an ARP frame. Runs on the Ethernet task - only during a sweep.
void record(const uint8_t ip[4], const uint8_t mac[6]) {
    const uint32_t v = ip32(ip);
    if (v == g_ourIp || v <= g_net || v >= g_bcast) return;  // only other hosts in our subnet
    for (int i = 0; i < g_count; ++i) {
        if (memcmp(g_hosts[i].ip, ip, 4) == 0) {
            memcpy(g_hosts[i].mac, mac, 6);  // refresh
            return;
        }
    }
    if (g_count < kMaxHosts) {
        memcpy(g_hosts[g_count].ip, ip, 4);
        memcpy(g_hosts[g_count].mac, mac, 6);
        g_count = g_count + 1;
    }
}

ethl2::Action tap(uint8_t* frame, uint32_t len, void*) {
    if (g_capturing) {
        arp::View v;
        if (arp::parse(frame, len, v)) record(v.senderIp, v.senderMac);
    }
    return ethl2::Action::Pass;  // never disturb the normal traffic
}

}  // namespace

int count() { return g_count; }
const Host& at(int i) {
    static const Host empty = {};
    return (i >= 0 && i < g_count) ? g_hosts[i] : empty;
}
void clear() { g_count = 0; }

void ingest(const uint8_t ip[4], const uint8_t mac[6]) {
    for (int i = 0; i < g_count; ++i) {
        if (memcmp(g_hosts[i].ip, ip, 4) == 0) {
            memcpy(g_hosts[i].mac, mac, 6);
            return;
        }
    }
    if (g_count < kMaxHosts) {
        memcpy(g_hosts[g_count].ip, ip, 4);
        memcpy(g_hosts[g_count].mac, mac, 6);
        g_count = g_count + 1;
    }
}

int scan(char* status, size_t statusSize) {
    if (c5::available()) {  // the W5500 is on the C5: sweep there and ingest the hosts it streams back
        const uint32_t prev = c5::ethHostsDoneMs();
        c5::requestEthHosts();  // clears the local table, asks the C5 to sweep
        const uint32_t t0 = millis();
        while (c5::ethHostsDoneMs() == prev && millis() - t0 < 20000) delay(50);
        char msg[48];
        snprintf(msg, sizeof(msg), "%d host%s on the wire", count(), count() == 1 ? "" : "s");
        say(status, statusSize, msg);
        return count();
    }
    if (!ethernet::started() || !ethernet::link().hasIp) {
        say(status, statusSize, "bring the wired link up first");
        return -1;
    }
    if (!ethl2::begin()) {
        say(status, statusSize, "raw L2 not ready");
        return -1;
    }

    const ethernet::Link& l = ethernet::link();
    ETH.macAddress(g_ourMac);
    g_ourIp = ip32(l.ip);
    const uint32_t mask = ip32(l.mask);
    g_net = g_ourIp & mask;
    g_bcast = g_net | ~mask;

    g_count = 0;
    g_capturing = true;
    ethl2::setTap(&tap, nullptr);

    uint8_t frame[arp::kFrameLen];
    uint32_t sent = 0;
    for (uint32_t host = g_net + 1; host < g_bcast && sent < kMaxSweep; ++host) {
        if (host == g_ourIp) continue;
        uint8_t targetIp[4];
        toBytes(host, targetIp);
        if (arp::buildRequest(frame, sizeof(frame), g_ourMac, l.ip, targetIp)) {
            ethl2::send(frame, arp::kFrameLen);
            ++sent;
        }
        delay(3);  // let the wire breathe; keeps the TX queue from overflowing
    }

    delay(kSettleMs);  // collect the late replies
    g_capturing = false;
    delay(50);  // let any in-flight tap finish before we read
    ethl2::setTap(nullptr, nullptr);

    char msg[48];
    snprintf(msg, sizeof(msg), "%d host%s on the wire", g_count, g_count == 1 ? "" : "s");
    say(status, statusSize, msg);
    MLOGI("ethhosts", "swept %u addresses, %d hosts", (unsigned)sent, g_count);
    return g_count;
}

}  // namespace ethhosts

// ---- console ----------------------------------------------------------------------------------

namespace {

void printHosts(Output& out) {
    const int n = ethhosts::count();
    out.printf("  %d host%s\r\n", n, n == 1 ? "" : "s");
    for (int i = 0; i < n; ++i) {
        const ethhosts::Host& h = ethhosts::at(i);
        out.printf("  %3u.%u.%u.%u   %02X:%02X:%02X:%02X:%02X:%02X\r\n", h.ip[0], h.ip[1], h.ip[2],
                   h.ip[3], h.mac[0], h.mac[1], h.mac[2], h.mac[3], h.mac[4], h.mac[5]);
    }
}

char g_cmdStatus[48] = "";
void scanJob() { ethhosts::scan(g_cmdStatus, sizeof(g_cmdStatus)); }

void cmdEthhosts(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2 && equalsIgnoreCase(argv[1], "scan")) {
        if (c5::available()) {  // the W5500 is on the C5: sweep on the worker so the link poll keeps running
            if (worker::start(&scanJob)) out.println("  sweeping on the C5... (run 'ethhosts' for the result)");
            else out.println("  busy (a background job is running)");
            return;
        }
        if (!ethernet::started() || !ethernet::link().hasIp) {
            out.println("  bring the wired link up first: 'eth up' (unmount the SD card first)");
            return;
        }
        char status[48];
        out.println("  sweeping the subnet with ARP...");
        ethhosts::scan(status, sizeof(status));
        out.printf("  %s\r\n", status);
        printHosts(out);
    } else if (argc < 2) {
        if (ethhosts::count() > 0) {
            printHosts(out);
        } else {
            out.println("  'ethhosts scan' finds the hosts on the wired network (ARP sweep)");
        }
    } else {
        out.println("usage: ethhosts [scan]");
    }
}

class EthhostsTool : public Tool {
public:
    const char* id() const override { return "ethhosts"; }
    const char* title() const override { return "LAN hosts"; }
    ToolCategory category() const override { return ToolCategory::Wired; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }

    void begin(CommandTable& commands) override {
        commands.add({"ethhosts", "[scan]", "Discover the hosts on the wired network (ARP sweep)",
                      cmdEthhosts, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::EthhostsTool;
MANTIS_TOOL(EthhostsTool)
