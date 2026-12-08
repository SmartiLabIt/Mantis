// Mantis - tool "wardrive": Wi-Fi access points tagged with the GPS position. See wardrive.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "wardrive.h"

#include <Arduino.h>
#include <SD.h>

#include <cstdio>
#include <cstring>

#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "mantis_wigle.h"
#include "tools/gps/gps.h"
#include "tools/wifiscan/wifiscan.h"

namespace mantis {

namespace wardrive {

namespace {

constexpr int kMaxLogged = 600;  // BSSIDs deduped per session (beyond this, duplicates may be written)

File g_file;
bool g_running = false;
bool g_fileOpen = false;
char g_path[64] = "";
int g_logged = 0;
uint32_t g_lastPass = 0;
uint32_t g_lastFlushMs = 0;
uint8_t g_seen[kMaxLogged][6];
int g_seenCount = 0;

bool alreadyLogged(const uint8_t* bssid) {
    for (int i = 0; i < g_seenCount; ++i)
        if (memcmp(g_seen[i], bssid, 6) == 0) return true;
    return false;
}

void markLogged(const uint8_t* bssid) {
    if (g_seenCount < kMaxLogged) {
        memcpy(g_seen[g_seenCount], bssid, 6);
        ++g_seenCount;
    }
}

}  // namespace

void start() {
    if (g_running) return;
    if (!sdcard::mount()) {
        MLOGW("wardrive", "no SD card: cannot log");
        return;
    }
    if (!files::newPath("wardrive", "csv", g_path, sizeof(g_path))) {
        MLOGW("wardrive", "could not make a file path");
        return;
    }
    g_file = SD.open(g_path, FILE_WRITE);
    if (!g_file) {
        MLOGW("wardrive", "could not open %s", g_path);
        g_path[0] = '\0';
        return;
    }
    char hdr[256];
    if (wigle::header(hdr, sizeof(hdr)) > 0) g_file.print(hdr);
    g_file.flush();

    g_fileOpen = true;
    g_logged = 0;
    g_seenCount = 0;
    g_lastPass = 0;
    g_lastFlushMs = millis();
    wifiscan::clear();
    wifiscan::start();
    g_running = true;
    MLOGI("wardrive", "logging to %s", g_path);
}

void stop() {
    if (!g_running) return;
    wifiscan::stop();
    if (g_fileOpen) {
        g_file.flush();
        g_file.close();
        g_fileOpen = false;
    }
    g_running = false;
    MLOGI("wardrive", "stopped: %d access points logged to %s", g_logged, g_path);
}

bool running() { return g_running; }
bool fileOpen() { return g_fileOpen; }
int logged() { return g_logged; }
const char* path() { return g_path; }

void poll() {
    if (!g_running) return;
    wifiscan::poll();

    const uint32_t pass = wifiscan::passes();
    if (pass == g_lastPass) return;  // sweep the table once per completed scan pass
    g_lastPass = pass;

    const nmea::Fix& fix = gps::fix();
    if (!fix.valid) return;  // without a position there is nothing to tag the access points with

    char ts[24];
    snprintf(ts, sizeof(ts), "%04u-%02u-%02u %02u:%02u:%02u", static_cast<unsigned>(fix.year),
             static_cast<unsigned>(fix.month), static_cast<unsigned>(fix.day),
             static_cast<unsigned>(fix.hour), static_cast<unsigned>(fix.minute),
             static_cast<unsigned>(fix.second));
    const int accuracy = fix.hdop > 0.0f ? static_cast<int>(fix.hdop * 5.0f + 0.5f) : 10;
    const int alt = static_cast<int>(fix.altitude + (fix.altitude < 0 ? -0.5f : 0.5f));

    const int n = wifiscan::count();
    for (int i = 0; i < n; ++i) {
        const wifiscan::Network& net = wifiscan::at(i);
        if (!wifiscan::fresh(net)) continue;
        if (alreadyLogged(net.bssid)) continue;
        char caps[48];
        wigle::capabilities(net.auth, net.wps, caps, sizeof(caps));
        char rowbuf[200];
        const int rw = wigle::row(rowbuf, sizeof(rowbuf), net.bssid, net.ssid, caps, ts, net.channel,
                                  net.rssi, fix.lat, fix.lon, alt, accuracy);
        if (rw > 0 && g_fileOpen) {
            g_file.print(rowbuf);
            markLogged(net.bssid);
            ++g_logged;
        }
    }
    if (g_fileOpen && millis() - g_lastFlushMs > 3000) {
        g_file.flush();
        g_lastFlushMs = millis();
    }
}

}  // namespace wardrive

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdWardrive(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2 && equalsIgnoreCase(argv[1], "stop")) {
        wardrive::stop();
        out.println("  stopped and saved");
        return;
    }
    if (!wardrive::running()) wardrive::start();
    if (!wardrive::running()) {
        out.println("  could not start: need an SD card (and GPS + Wi-Fi)");
        return;
    }
    out.printf("  logging to %s: %d access point(s)", wardrive::path(), wardrive::logged());
    if (!gps::fix().valid) out.print(" - waiting for a GPS fix to tag");
    out.println("");
    out.println("  'wardrive stop' to end");
}

class WardriveTool : public Tool {
public:
    const char* id() const override { return "wardrive"; }
    const char* title() const override { return "Wardrive"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24 | hal::CapGps | hal::CapSdCard; }

    void begin(CommandTable& commands) override {
        commands.add({"wardrive", "[stop]", "Log Wi-Fi access points with GPS position (WiGLE CSV)",
                      cmdWardrive, this});
    }
    void loop() override { wardrive::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::WardriveTool;
MANTIS_TOOL(WardriveTool)
