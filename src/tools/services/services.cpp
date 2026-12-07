// Mantis - mDNS service discovery. See services.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "services.h"

#include <Arduino.h>
#include <ESPmDNS.h>

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "tools/ethernet/ethernet.h"

namespace mantis {

namespace services {

namespace {

constexpr int kMax = 48;

struct Query {
    const char* service;  // the mDNS service, without the "._tcp"
    const char* label;    // a friendly name for it
};

// The common services a home or small-office device announces. Kept short, the ones that say
// something about what a device is.
const Query kQueries[] = {
    {"_http", "Web"},        {"_https", "Web (TLS)"},  {"_ssh", "SSH"},
    {"_sftp-ssh", "SFTP"},   {"_ipp", "Printer"},      {"_printer", "Printer"},
    {"_smb", "File (SMB)"},  {"_afpovertcp", "File (AFP)"}, {"_airplay", "AirPlay"},
    {"_raop", "AirPlay"},    {"_googlecast", "Chromecast"}, {"_spotify-connect", "Spotify"},
    {"_workstation", "Host"},{"_hap", "HomeKit"},
};

Service g_svc[kMax];
int g_count = 0;

void say(char* status, size_t statusSize, const char* s) {
    if (status && statusSize) {
        strncpy(status, s, statusSize - 1);
        status[statusSize - 1] = '\0';
    }
}

bool add(const char* name, const char* label, const IPAddress& ip, uint16_t port) {
    uint8_t b[4] = {ip[0], ip[1], ip[2], ip[3]};
    for (int i = 0; i < g_count; ++i) {  // one row per endpoint
        if (g_svc[i].port == port && memcmp(g_svc[i].ip, b, 4) == 0) return false;
    }
    if (g_count >= kMax) return false;
    Service& s = g_svc[g_count];
    strncpy(s.name, (name && name[0]) ? name : "?", sizeof(s.name) - 1);
    s.name[sizeof(s.name) - 1] = '\0';
    strncpy(s.kind, label, sizeof(s.kind) - 1);
    s.kind[sizeof(s.kind) - 1] = '\0';
    memcpy(s.ip, b, 4);
    s.port = port;
    ++g_count;
    return true;
}

}  // namespace

int count() { return g_count; }
const Service& at(int i) {
    static const Service empty = {};
    return (i >= 0 && i < g_count) ? g_svc[i] : empty;
}
void clear() { g_count = 0; }

int scan(char* status, size_t statusSize) {
    if (!ethernet::started() || !ethernet::link().hasIp) {
        say(status, statusSize, "bring the wired link up first");
        return -1;
    }
    g_count = 0;
    MDNS.end();
    MDNS.begin("mantis");
    for (const Query& q : kQueries) {
        const int n = MDNS.queryService(q.service, "tcp");
        for (int i = 0; i < n; ++i) {
            String inst = MDNS.instanceName(i);
            if (inst.length() == 0) inst = MDNS.hostname(i);
            add(inst.c_str(), q.label, MDNS.address(i), MDNS.port(i));
        }
    }
    MDNS.end();

    char msg[48];
    snprintf(msg, sizeof(msg), "%d service%s on the wire", g_count, g_count == 1 ? "" : "s");
    say(status, statusSize, msg);
    MLOGI("services", "mDNS: %d services", g_count);
    return g_count;
}

}  // namespace services

// ---- console ----------------------------------------------------------------------------------

namespace {

void printServices(Output& out) {
    const int n = services::count();
    out.printf("  %d service%s\r\n", n, n == 1 ? "" : "s");
    for (int i = 0; i < n; ++i) {
        const services::Service& s = services::at(i);
        out.printf("  %-12s %u.%u.%u.%u:%u  %s\r\n", s.kind, s.ip[0], s.ip[1], s.ip[2], s.ip[3],
                   s.port, s.name);
    }
}

void cmdServices(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2 && equalsIgnoreCase(argv[1], "scan")) {
        if (!ethernet::started() || !ethernet::link().hasIp) {
            out.println("  bring the wired link up first: 'eth up' (unmount the SD card first)");
            return;
        }
        char status[48];
        out.println("  asking mDNS for the common services (about ten seconds)...");
        services::scan(status, sizeof(status));
        out.printf("  %s\r\n", status);
        printServices(out);
    } else if (argc < 2) {
        if (services::count() > 0) {
            printServices(out);
        } else {
            out.println("  'services scan' discovers the devices on the wired network (mDNS)");
        }
    } else {
        out.println("usage: services [scan]");
    }
}

class ServicesTool : public Tool {
public:
    const char* id() const override { return "services"; }
    const char* title() const override { return "Services"; }
    ToolCategory category() const override { return ToolCategory::Wired; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }

    void begin(CommandTable& commands) override {
        commands.add({"services", "[scan]", "Discover devices on the wired network by mDNS service",
                      cmdServices, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::ServicesTool;
MANTIS_TOOL(ServicesTool)
