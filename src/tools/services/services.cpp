// Mantis - mDNS service discovery. See services.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "services.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <errno.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <strings.h>

#include <cstdio>
#include <cstring>

#include "core/psram.h"
#include "core/log.h"
#include "core/tool.h"
#include "core/worker.h"
#include "hal/hal.h"
#include "mantis_netbios.h"
#include "tools/ethernet/ethernet.h"
#include "tools/link/link.h"  // when the W5500 is on the C5, the master discovers there over the link

namespace mantis {

namespace services {

namespace {

constexpr int kMax = 128;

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

PsramArray<Service, kMax> g_svc;  // in PSRAM (core/psram.h)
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

uint32_t ip32(const uint8_t ip[4]) {
    return ((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) | ((uint32_t)ip[2] << 8) | ip[3];
}

int udpSocket(int timeoutMs) {
    const int s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) return -1;
    struct timeval tv;
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    return s;
}

IPAddress fromNet(uint32_t netOrderAddr) {
    const uint32_t a = ntohl(netOrderAddr);
    return IPAddress((a >> 24) & 0xFF, (a >> 16) & 0xFF, (a >> 8) & 0xFF, a & 0xFF);
}

// Copy the value of an HTTP-style header line (case-insensitive key) from an SSDP response.
void header(const char* resp, const char* key, char* out, size_t cap) {
    out[0] = '\0';
    const size_t klen = strlen(key);
    for (const char* line = resp; line && *line;) {
        if (strncasecmp(line, key, klen) == 0) {
            const char* p = line + klen;
            while (*p == ' ' || *p == ':') ++p;
            size_t n = 0;
            while (p[n] && p[n] != '\r' && p[n] != '\n' && n + 1 < cap) ++n;
            memcpy(out, p, n);
            out[n] = '\0';
            return;
        }
        const char* nl = strchr(line, '\n');
        line = nl ? nl + 1 : nullptr;
    }
}

// SSDP (UPnP): a multicast M-SEARCH, then collect the SERVER line from each reply.
void scanSsdp() {
    const int s = udpSocket(300);
    if (s < 0) return;
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(1900);
    dst.sin_addr.s_addr = htonl(0xEFFFFFFA);  // 239.255.255.250
    static const char kMsearch[] =
        "M-SEARCH * HTTP/1.1\r\n"
        "HOST: 239.255.255.250:1900\r\n"
        "MAN: \"ssdp:discover\"\r\n"
        "MX: 2\r\n"
        "ST: ssdp:all\r\n\r\n";
    for (int i = 0; i < 2; ++i)
        ::sendto(s, kMsearch, sizeof(kMsearch) - 1, 0, (struct sockaddr*)&dst, sizeof(dst));

    const uint32_t deadline = millis() + 2500;
    char buf[600];
    while ((int32_t)(deadline - millis()) > 0) {
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        const int n = ::recvfrom(s, buf, sizeof(buf) - 1, 0, (struct sockaddr*)&from, &fl);
        if (n <= 0) continue;
        buf[n] = '\0';
        char server[48];
        header(buf, "SERVER", server, sizeof(server));
        add(server[0] ? server : "UPnP device", "UPnP", fromNet(from.sin_addr.s_addr), 1900);
    }
    ::close(s);
}

// NetBIOS: a node-status query to each host, then read the computer name out of the replies.
void scanNetbios() {
    const ethernet::Link& l = ethernet::link();
    const int s = udpSocket(300);
    if (s < 0) return;
    uint8_t q[netbios::kQueryLen];
    netbios::buildQuery(q, sizeof(q));
    const uint32_t mask = ip32(l.mask), me = ip32(l.ip);
    const uint32_t net = me & mask, bcast = net | ~mask;
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(netbios::kPort);
    uint32_t sent = 0;
    for (uint32_t h = net + 1; h < bcast && sent < 1024; ++h) {
        if (h == me) continue;
        dst.sin_addr.s_addr = htonl(h);
        ::sendto(s, q, sizeof(q), 0, (struct sockaddr*)&dst, sizeof(dst));
        if ((++sent & 0x0F) == 0) delay(2);  // let the TX queue breathe
    }
    const uint32_t deadline = millis() + 2500;
    uint8_t buf[256];
    while ((int32_t)(deadline - millis()) > 0) {
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        const int n = ::recvfrom(s, buf, sizeof(buf), 0, (struct sockaddr*)&from, &fl);
        if (n <= 0) continue;
        char name[18];
        if (netbios::parseName(buf, (size_t)n, name, sizeof(name)))
            add(name, "PC", fromNet(from.sin_addr.s_addr), netbios::kPort);
    }
    ::close(s);
}

// The discovery itself (mDNS + SSDP + NetBIOS), ~40 s. The caller clears g_count first. On the C5 it
// runs on a task (scanTask) so the inter-board link keeps pumping instead of freezing for the scan.
volatile bool g_scanBusy = false;
void runScan() {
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
    scanSsdp();     // UPnP devices (TVs, routers, media servers)
    scanNetbios();  // Windows computer names
}
void scanTask(void*) {
    runScan();
    g_scanBusy = false;
    vTaskDelete(nullptr);
}

}  // namespace

int count() { return g_count; }
const Service& at(int i) {
    static const Service empty = {};
    return (i >= 0 && i < g_count) ? g_svc[i] : empty;
}
void clear() { g_count = 0; }

void ingest(const char* name, const char* kind, const uint8_t ip[4], uint16_t port) {
    for (int i = 0; i < g_count; ++i) {
        if (g_svc[i].port == port && memcmp(g_svc[i].ip, ip, 4) == 0) return;
    }
    if (g_count >= kMax) return;
    Service& s = g_svc[g_count];
    strncpy(s.name, (name && name[0]) ? name : "?", sizeof(s.name) - 1);
    s.name[sizeof(s.name) - 1] = '\0';
    strncpy(s.kind, (kind && kind[0]) ? kind : "?", sizeof(s.kind) - 1);
    s.kind[sizeof(s.kind) - 1] = '\0';
    memcpy(s.ip, ip, 4);
    s.port = port;
    ++g_count;
}

bool scanBusy() { return g_scanBusy; }

void startScan() {  // async discovery on a task, so the C5's inter-board link keeps pumping (~40 s scan)
    if (g_scanBusy) return;
    g_count = 0;
    g_scanBusy = true;
    if (xTaskCreate(scanTask, "services", 8192, nullptr, 1, nullptr) != pdPASS) {
        runScan();  // no task could be created: fall back to blocking
        g_scanBusy = false;
    }
}

int scan(char* status, size_t statusSize) {
    if (c5::available()) {  // the W5500 is on the C5: discover there and ingest the streamed services
        const uint32_t seq = c5::ethJobSeq();
        const uint32_t prev = c5::servicesDoneMs();
        c5::requestServices();
        const uint32_t t0 = millis();
        // the C5 brings its link up first (10 s at most), then mDNS is slow (~40 s)
        while (c5::servicesDoneMs() == prev && millis() - t0 < 65000) delay(50);
        if (c5::servicesDoneMs() == prev) {
            say(status, statusSize, "no answer from the C5");
            return -1;
        }
        if (c5::ethJobSeq() != seq && c5::ethJobKind() == link::EthJobServices &&
            c5::ethJobResult() != link::EthJobOk) {
            say(status, statusSize, ethernet::jobText(c5::ethJobResult()));
            return -1;
        }
        char msg[48];
        snprintf(msg, sizeof(msg), "%d service%s on the wire", count(), count() == 1 ? "" : "s");
        say(status, statusSize, msg);
        return count();
    }
    if (!ethernet::started() || !ethernet::link().hasIp) {
        say(status, statusSize, "bring the wired link up first");
        return -1;
    }
    g_count = 0;
    runScan();  // blocking discovery (single-board, or the C5 falling back without a task)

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

char g_cmdStatus[48] = "";
void scanJob() { services::scan(g_cmdStatus, sizeof(g_cmdStatus)); }

void cmdServices(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2 && equalsIgnoreCase(argv[1], "scan")) {
        if (c5::available()) {  // the W5500 is on the C5: discover on the worker so the link poll keeps running
            if (worker::start(&scanJob)) out.println("  discovering on the C5... (run 'services' for the result)");
            else out.println("  busy (a background job is running)");
            return;
        }
        if (!ethernet::started() || !ethernet::link().hasIp) {
            out.println("  bring the wired link up first: 'eth up' (unmount the SD card first)");
            return;
        }
        char status[48];
        out.println("  discovering over mDNS, SSDP and NetBIOS (about twenty seconds)...");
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
        services::g_svc.data();  // the table in PSRAM, before any other task can touch it
        commands.add({"services", "[scan]",
                      "Discover devices on the wired network (mDNS, SSDP/UPnP, NetBIOS)", cmdServices,
                      this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::ServicesTool;
MANTIS_TOOL(ServicesTool)
