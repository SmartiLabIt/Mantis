// Mantis - ARP man-in-the-middle watch. See arpguard.h.
//
// SPDX-License-Identifier: GPL-3.0-only
#include "arpguard.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_arp.h"
#include "mantis_arpwatch.h"
#include "net/ethl2.h"
#include "tools/ethernet/ethernet.h"
#include "tools/link/link.h"  // when the W5500 is on the C5, the master watches there over the link

namespace mantis {

namespace arpguard {

namespace {

constexpr int kRing = 16;

arpwatch::Watch g_watch;
Alert g_alerts[kRing];
volatile int g_alertTotal = 0;
int g_head = 0;  // next slot to write
volatile bool g_running = false;
char g_problem[40] = "";  // why the C5 could not start the watch (master side)
int g_mirrorBindings = 0;  // bindings count mirrored from the C5 (master side)
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

void pushAlert(const uint8_t ip[4], const uint8_t mac[6], uint8_t kind) {
    // Skip a repeat of the most recent alert (the poisoning repeats every couple of seconds).
    const int last = (g_head - 1 + kRing) % kRing;
    if (g_alertTotal > 0 && g_alerts[last].kind == kind && memcmp(g_alerts[last].ip, ip, 4) == 0 &&
        memcmp(g_alerts[last].mac, mac, 6) == 0) {
        return;
    }
    memcpy(g_alerts[g_head].ip, ip, 4);
    memcpy(g_alerts[g_head].mac, mac, 6);
    g_alerts[g_head].kind = kind;
    g_head = (g_head + 1) % kRing;
    g_alertTotal = g_alertTotal + 1;
}

ethl2::Action tap(uint8_t* frame, uint32_t len, void*) {
    if (g_running) {
        arp::View v;
        if (arp::parse(frame, len, v)) {
            portENTER_CRITICAL(&g_mux);
            const arpwatch::Alert a = g_watch.feed(v.senderIp, v.senderMac);
            if (a == arpwatch::Alert::MacChanged) {
                pushAlert(v.senderIp, v.senderMac, 1);
            } else if (a == arpwatch::Alert::MultiClaim) {
                pushAlert(v.senderIp, v.senderMac, 2);
            }
            portEXIT_CRITICAL(&g_mux);
        }
    }
    return ethl2::Action::Pass;  // passive: never disturb the traffic
}

}  // namespace

bool running() { return g_running; }

void failed(const char* why) {
    strncpy(g_problem, why ? why : "", sizeof(g_problem) - 1);
    g_problem[sizeof(g_problem) - 1] = '\0';
    g_running = false;
}
const char* problem() { return g_problem; }

void ingestSnapshot(int bindings, int alertTotal, const Alert* alerts, int n) {
    portENTER_CRITICAL(&g_mux);
    g_mirrorBindings = bindings;
    g_alertTotal = alertTotal;
    g_head = 0;  // recentAlerts reads g_alerts[kRing-1-i] for position i with g_head = 0
    if (n > kRing) n = kRing;
    for (int i = 0; i < n; ++i) g_alerts[kRing - 1 - i] = alerts[i];  // alerts[] is newest-first
    portEXIT_CRITICAL(&g_mux);
}

void start(char* status, size_t statusSize) {
    g_problem[0] = '\0';
    if (c5::available()) {  // the W5500 is on the C5: watch there; the C5 streams snapshots to us
        c5::arpwatchStart();
        g_running = true;
        g_alertTotal = 0;
        g_head = 0;
        g_mirrorBindings = 0;
        if (status && statusSize) strncpy(status, "watching for ARP spoofing", statusSize - 1);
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
    portENTER_CRITICAL(&g_mux);
    g_watch.reset();
    g_head = 0;
    g_alertTotal = 0;
    portEXIT_CRITICAL(&g_mux);
    g_running = true;
    ethl2::setTap(&tap, nullptr);
    if (status && statusSize) strncpy(status, "watching for ARP spoofing", statusSize - 1);
    MLOGI("arpwatch", "started");
}

void stop() {
    if (c5::available()) {  // the W5500 is on the C5: stop watching there
        c5::arpwatchStop();
        g_running = false;
        return;
    }
    g_running = false;
    ethl2::setTap(nullptr, nullptr);
    MLOGI("arpwatch", "stopped");
}

int bindingCount() {
    if (c5::available()) return g_mirrorBindings;  // mirrored from the C5
    portENTER_CRITICAL(&g_mux);
    const int n = g_watch.bindingCount();
    portEXIT_CRITICAL(&g_mux);
    return n;
}

int alertCount() { return g_alertTotal; }

int recentAlerts(Alert* out, int max) {
    if (out == nullptr || max <= 0) return 0;
    portENTER_CRITICAL(&g_mux);
    const int have = g_alertTotal < kRing ? g_alertTotal : kRing;
    const int n = have < max ? have : max;
    for (int i = 0; i < n; ++i) {
        const int idx = (g_head - 1 - i + 2 * kRing) % kRing;  // newest first
        out[i] = g_alerts[idx];
    }
    portEXIT_CRITICAL(&g_mux);
    return n;
}

void clear() {
    if (c5::available()) {  // the W5500 is on the C5: clear there too
        c5::arpwatchClear();
        portENTER_CRITICAL(&g_mux);
        g_head = 0;
        g_alertTotal = 0;
        g_mirrorBindings = 0;
        portEXIT_CRITICAL(&g_mux);
        return;
    }
    portENTER_CRITICAL(&g_mux);
    g_watch.reset();
    g_head = 0;
    g_alertTotal = 0;
    portEXIT_CRITICAL(&g_mux);
}

}  // namespace arpguard

// ---- console ----------------------------------------------------------------------------------

namespace {

const char* kindName(uint8_t kind) { return kind == 1 ? "MAC changed" : "MAC claims many IPs"; }

void cmdArpwatch(int argc, const char* const argv[], Output& out, void*) {
    char status[48];
    if (argc >= 2 && equalsIgnoreCase(argv[1], "stop")) {
        arpguard::stop();
        out.println("  stopped");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "clear")) {
        arpguard::clear();
        out.println("  cleared");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "start")) {
        if (!c5::available() && (!ethernet::started() || !ethernet::link().hasIp)) {  // the C5 brings its own up
            out.println("  bring the wired link up first: 'eth up' (unmount the SD card first)");
            return;
        }
        arpguard::start(status, sizeof(status));
        out.printf("  %s\r\n", status);
        return;
    }
    // status
    out.printf("  %s: %d bindings, %d alert%s\r\n", arpguard::running() ? "watching" : "stopped",
               arpguard::bindingCount(), arpguard::alertCount(), arpguard::alertCount() == 1 ? "" : "s");
    arpguard::Alert a[8];
    const int n = arpguard::recentAlerts(a, 8);
    for (int i = 0; i < n; ++i) {
        out.printf("  ! %u.%u.%u.%u is at %02X:%02X:%02X:%02X:%02X:%02X (%s)\r\n", a[i].ip[0], a[i].ip[1],
                   a[i].ip[2], a[i].ip[3], a[i].mac[0], a[i].mac[1], a[i].mac[2], a[i].mac[3], a[i].mac[4],
                   a[i].mac[5], kindName(a[i].kind));
    }
    if (n == 0 && arpguard::running()) out.println("  no spoofing seen");
}

class ArpWatchTool : public Tool {
public:
    const char* id() const override { return "arpwatch"; }
    const char* title() const override { return "ARP watch"; }
    ToolCategory category() const override { return ToolCategory::Wired; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }

    void begin(CommandTable& commands) override {
        commands.add({"arpwatch", "[start | stop | clear]",
                      "Detect an ARP man-in-the-middle on the wire (passive)", cmdArpwatch, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::ArpWatchTool;
MANTIS_TOOL(ArpWatchTool)
