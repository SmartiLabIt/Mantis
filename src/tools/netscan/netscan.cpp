// Mantis - tool "netscan": join a network and look at it. See netscan.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "netscan.h"

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <errno.h>
#include <fcntl.h>
#include <lwip/sockets.h>

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "hal/hal.h"
#include "mantis_ports.h"

namespace mantis {

namespace netscan {

namespace {

Link g_link;
char g_ssid[33] = "";
char g_pass[65] = "";
bool g_credsLoaded = false;

uint16_t g_open[32];
int g_openCount = 0;
uint8_t g_target[4] = {0, 0, 0, 0};

constexpr uint32_t kConnectMs = 10000;  // time to join the network
constexpr int32_t kProbeMs = 350;       // how long to wait on one port
constexpr const char* kPrefsNs = "netscan";

void loadCreds() {
    if (g_credsLoaded) return;
    Preferences p;
    if (p.begin(kPrefsNs, true)) {
        const String s = p.getString("ssid", "");
        const String w = p.getString("pass", "");
        strncpy(g_ssid, s.c_str(), sizeof(g_ssid) - 1);
        strncpy(g_pass, w.c_str(), sizeof(g_pass) - 1);
        p.end();
    }
    g_credsLoaded = true;
}

void say(char* status, size_t statusSize, const char* s) {
    if (status && statusSize) {
        strncpy(status, s, statusSize - 1);
        status[statusSize - 1] = '\0';
    }
}

void copyIp(uint8_t out[4], const IPAddress& ip) {
    for (int i = 0; i < 4; ++i) out[i] = ip[i];
}

// The arbiter's stop hook for our station connection.
void netStop() {
    WiFi.disconnect(true, false);
    g_link = Link{};
}

bool isZero(const uint8_t ip[4]) {
    return (ip[0] | ip[1] | ip[2] | ip[3]) == 0;
}

// A raw non-blocking TCP connect to one port, so we control the timeout and do not trip the
// Arduino client's error logging on every closed port. Returns true if the port is open.
//   - connect succeeds          -> open
//   - connection refused (RST)  -> closed (host up), not open
//   - nothing within the timeout -> filtered or host down, not open
bool probePort(const uint8_t ip[4], uint16_t port, int timeoutMs) {
    const int s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s < 0) return false;
    ::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL, 0) | O_NONBLOCK);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr =
        htonl(((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) | ((uint32_t)ip[2] << 8) | ip[3]);

    bool open = false;
    const int r = ::connect(s, (struct sockaddr*)&addr, sizeof(addr));
    if (r == 0) {
        open = true;  // connected straight away
    } else if (errno == EINPROGRESS) {
        fd_set wset;
        FD_ZERO(&wset);
        FD_SET(s, &wset);
        struct timeval tv;
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        if (::select(s + 1, nullptr, &wset, nullptr, &tv) > 0) {
            int err = 0;
            socklen_t len = sizeof(err);
            ::getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &len);
            open = (err == 0);
        }
    }
    ::close(s);
    return open;
}

}  // namespace

bool hasCreds() {
    loadCreds();
    return g_ssid[0] != '\0';
}
const char* savedSsid() {
    loadCreds();
    return g_ssid;
}

void saveCreds(const char* ssid, const char* pass) {
    strncpy(g_ssid, ssid ? ssid : "", sizeof(g_ssid) - 1);
    g_ssid[sizeof(g_ssid) - 1] = '\0';
    strncpy(g_pass, pass ? pass : "", sizeof(g_pass) - 1);
    g_pass[sizeof(g_pass) - 1] = '\0';
    g_credsLoaded = true;
    Preferences p;
    if (p.begin(kPrefsNs, false)) {
        p.putString("ssid", g_ssid);
        p.putString("pass", g_pass);
        p.end();
    }
}

void forgetCreds() {
    g_ssid[0] = '\0';
    g_pass[0] = '\0';
    g_credsLoaded = true;
    Preferences p;
    if (p.begin(kPrefsNs, false)) {
        p.clear();
        p.end();
    }
}

bool joined() { return g_link.joined && WiFi.status() == WL_CONNECTED; }
const Link& link() { return g_link; }

bool join(const char* ssid, const char* pass, char* status, size_t statusSize) {
    if (ssid == nullptr || ssid[0] == '\0') {
        say(status, statusSize, "no network set");
        return false;
    }
    if (joined() && g_ssid[0] && strcmp(ssid, g_ssid) == 0) {
        say(status, statusSize, "already on the network");
        return true;
    }

    wifiradio::claim(&netStop);  // station mode, radio on; stops the passive scanner
    WiFi.begin(ssid, pass);
    const uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < kConnectMs) delay(100);
    if (WiFi.status() != WL_CONNECTED) {
        WiFi.disconnect(true, false);
        wifiradio::release(&netStop);
        g_link = Link{};
        say(status, statusSize, "could not join the network");
        MLOGW("netscan", "join failed: %s", ssid);
        return false;
    }

    g_link = Link{};
    g_link.joined = true;
    copyIp(g_link.ip, WiFi.localIP());
    copyIp(g_link.gw, WiFi.gatewayIP());
    copyIp(g_link.mask, WiFi.subnetMask());
    copyIp(g_link.dns, WiFi.dnsIP());
    say(status, statusSize, "joined");
    MLOGI("netscan", "joined %s: %u.%u.%u.%u", ssid, g_link.ip[0], g_link.ip[1], g_link.ip[2],
          g_link.ip[3]);
    return true;
}

bool joinSaved(char* status, size_t statusSize) {
    loadCreds();
    return join(g_ssid, g_pass, status, statusSize);
}

void leave() {
    if (g_link.joined || WiFi.status() == WL_CONNECTED) {
        WiFi.disconnect(true, false);
        wifiradio::release(&netStop);
    }
    g_link = Link{};
}

int scanHost(const uint8_t ip[4], char* status, size_t statusSize) {
    if (!joined()) {
        say(status, statusSize, "not on a network");
        return -1;
    }
    if (ip == nullptr || isZero(ip)) {
        say(status, statusSize, "no host to scan");
        return -1;
    }
    for (int i = 0; i < 4; ++i) g_target[i] = ip[i];
    g_openCount = 0;
    const int n = ports::commonCount();
    for (int i = 0; i < n && g_openCount < (int)(sizeof(g_open) / sizeof(g_open[0])); ++i) {
        const uint16_t port = ports::kCommon[i];
        if (probePort(ip, port, kProbeMs)) g_open[g_openCount++] = port;
        delay(1);
    }
    char msg[48];
    snprintf(msg, sizeof(msg), "%d open port%s on %u.%u.%u.%u", g_openCount,
             g_openCount == 1 ? "" : "s", ip[0], ip[1], ip[2], ip[3]);
    say(status, statusSize, msg);
    MLOGI("netscan", "scan %u.%u.%u.%u: %d open", ip[0], ip[1], ip[2], ip[3], g_openCount);
    return g_openCount;
}

int scanGateway(char* status, size_t statusSize) {
    if (!joined()) {
        say(status, statusSize, "not on a network");
        return -1;
    }
    return scanHost(g_link.gw, status, statusSize);
}

bool scanSaved(char* status, size_t statusSize) {
    if (!joined()) {
        if (!joinSaved(status, statusSize)) return false;
    }
    scanGateway(status, statusSize);
    return true;
}

int openCount() { return g_openCount; }
uint16_t openAt(int i) { return (i >= 0 && i < g_openCount) ? g_open[i] : 0; }
const uint8_t* lastTarget() { return g_target; }
void clearPorts() { g_openCount = 0; }

}  // namespace netscan

// ---- console ----------------------------------------------------------------------------------

namespace {

void printLink(Output& out) {
    const netscan::Link& l = netscan::link();
    if (!netscan::joined()) {
        out.println("  not on a network");
        return;
    }
    out.printf("  IP      %u.%u.%u.%u\r\n", l.ip[0], l.ip[1], l.ip[2], l.ip[3]);
    out.printf("  gateway %u.%u.%u.%u\r\n", l.gw[0], l.gw[1], l.gw[2], l.gw[3]);
    out.printf("  subnet  %u.%u.%u.%u\r\n", l.mask[0], l.mask[1], l.mask[2], l.mask[3]);
    out.printf("  DNS     %u.%u.%u.%u\r\n", l.dns[0], l.dns[1], l.dns[2], l.dns[3]);
}

void printPorts(Output& out) {
    const int n = netscan::openCount();
    const uint8_t* t = netscan::lastTarget();
    out.printf("  %u.%u.%u.%u: %d open port%s\r\n", t[0], t[1], t[2], t[3], n, n == 1 ? "" : "s");
    for (int i = 0; i < n; ++i) {
        const uint16_t p = netscan::openAt(i);
        out.printf("  %5u  %s\r\n", p, ports::name(p));
    }
}

void cmdNetscan(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printLink(out);
        if (netscan::openCount() > 0 || netscan::lastTarget()[0]) printPorts(out);
        out.println("  'netscan net <ssid> <pass>' to set a network; 'netscan scan [ip]' to scan");
        return;
    }
    const char* sub = argv[1];
    char status[48];
    if (equalsIgnoreCase(sub, "net") && argc >= 4) {
        netscan::saveCreds(argv[2], argv[3]);
        out.printf("  network saved (%s); joining...\r\n", argv[2]);
        netscan::joinSaved(status, sizeof(status));
        out.printf("  %s\r\n", status);
        printLink(out);
    } else if (equalsIgnoreCase(sub, "join")) {
        if (!netscan::hasCreds()) {
            out.println("  no network saved: 'netscan net <ssid> <pass>' first");
            return;
        }
        out.printf("  joining %s...\r\n", netscan::savedSsid());
        netscan::joinSaved(status, sizeof(status));
        out.printf("  %s\r\n", status);
        printLink(out);
    } else if (equalsIgnoreCase(sub, "scan")) {
        if (!netscan::joined() && !netscan::joinSaved(status, sizeof(status))) {
            out.printf("  %s\r\n", status);
            return;
        }
        int r;
        if (argc >= 3) {
            IPAddress ip;
            if (!ip.fromString(argv[2])) {
                out.println("  bad IP address");
                return;
            }
            uint8_t b[4] = {ip[0], ip[1], ip[2], ip[3]};
            out.printf("  scanning %s...\r\n", argv[2]);
            r = netscan::scanHost(b, status, sizeof(status));
        } else {
            const netscan::Link& l = netscan::link();
            out.printf("  scanning gateway %u.%u.%u.%u...\r\n", l.gw[0], l.gw[1], l.gw[2], l.gw[3]);
            r = netscan::scanGateway(status, sizeof(status));
        }
        out.printf("  %s\r\n", status);
        if (r >= 0) printPorts(out);
    } else if (equalsIgnoreCase(sub, "leave")) {
        netscan::leave();
        out.println("  left the network");
    } else if (equalsIgnoreCase(sub, "forget")) {
        netscan::forgetCreds();
        out.println("  saved network cleared");
    } else {
        out.println("usage: netscan [net <ssid> <pass> | join | scan [ip] | leave | forget]");
    }
}

class NetscanTool : public Tool {
public:
    const char* id() const override { return "netscan"; }
    const char* title() const override { return "Network scan"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        commands.add({"netscan", "[net <ssid> <pass> | join | scan [ip] | leave | forget]",
                      "Join your network: link info and a port scan of a host", cmdNetscan, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::NetscanTool;
MANTIS_TOOL(NetscanTool)
