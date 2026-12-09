// Mantis - tool "wardrive": Wi-Fi access points tagged with the GPS position. See wardrive.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "wardrive.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "mantis_geo.h"
#include "mantis_wigle.h"
#include "tools/gps/gps.h"
#include "tools/link/link.h"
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
uint32_t g_lastPass = 0;      // last wifiscan pass swept (local radio)
uint32_t g_lastC5Done = 0;    // last C5 scan completion swept (c5::wifiDoneMs)
uint32_t g_lastFlushMs = 0;
uint8_t g_seen[kMaxLogged][6];
int g_seenCount = 0;

// Exclusion zones: a centre and a radius. Inside one, access points are not logged (privacy). Kept
// in NVS so they survive restarts.
struct Zone {
    double lat;
    double lon;
    float radius;
};
constexpr int kMaxZones = 4;
Zone g_zones[kMaxZones];
int g_zoneCount = 0;
bool g_zonesLoaded = false;
bool g_inExclusion = false;

void loadZones() {
    if (g_zonesLoaded) return;
    g_zonesLoaded = true;
    Preferences p;
    if (p.begin("wardrive", true)) {
        g_zoneCount = p.getInt("zonen", 0);
        if (g_zoneCount < 0) g_zoneCount = 0;
        if (g_zoneCount > kMaxZones) g_zoneCount = kMaxZones;
        if (g_zoneCount > 0) p.getBytes("zones", g_zones, sizeof(Zone) * g_zoneCount);
        p.end();
    }
}

void saveZones() {
    Preferences p;
    if (p.begin("wardrive", false)) {
        p.putInt("zonen", g_zoneCount);
        // Only the count is read back when it is 0, so stale zone bytes are never used: no remove,
        // which would log an error when the key was never written.
        if (g_zoneCount > 0) p.putBytes("zones", g_zones, sizeof(Zone) * g_zoneCount);
        p.end();
    }
}

bool inAnyZone(double lat, double lon) {
    for (int i = 0; i < g_zoneCount; ++i)
        if (geo::withinRadius(lat, lon, g_zones[i].lat, g_zones[i].lon, g_zones[i].radius)) return true;
    return false;
}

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

// Sweep the current scan table once and log every fresh, not-yet-seen access point with the GPS
// position. The table is filled either by the local radio or, over the link, by the C5.
void sweepAndLog() {
    const nmea::Fix& fix = gps::fix();
    g_inExclusion = fix.valid && inAnyZone(fix.lat, fix.lon);
    // Need a usable position with a date/time (WiGLE rejects a "0000-00-00" timestamp) and not inside
    // an exclusion zone.
    if (!fix.valid || !fix.hasDate || !fix.hasTime || g_inExclusion) return;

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
        char rowbuf[256];  // worst case: 32-char SSID with quotes doubled + enterprise caps + coords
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

}  // namespace

void start() {
    if (g_running) return;
    loadZones();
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
    if (c5::available()) {
        c5::requestWifi();  // the C5 does the scanning; we log what it streams back
        g_lastC5Done = c5::wifiDoneMs();
    } else {
        wifiscan::clear();
        wifiscan::start();
    }
    g_running = true;
    MLOGI("wardrive", "logging to %s", g_path);
}

void stop() {
    if (!g_running) return;
    if (!c5::available()) wifiscan::stop();  // the C5's scan auto-stops after it streams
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
bool inExclusion() { return g_inExclusion; }

int zoneCount() {
    loadZones();
    return g_zoneCount;
}

void zoneAt(int i, double& lat, double& lon, float& radius) {
    lat = g_zones[i].lat;
    lon = g_zones[i].lon;
    radius = g_zones[i].radius;
}

bool addZone(double lat, double lon, float radius) {
    loadZones();
    if (g_zoneCount >= kMaxZones) return false;
    g_zones[g_zoneCount].lat = lat;
    g_zones[g_zoneCount].lon = lon;
    g_zones[g_zoneCount].radius = radius;
    ++g_zoneCount;
    saveZones();
    return true;
}

void clearZones() {
    loadZones();
    g_zoneCount = 0;
    saveZones();
}

bool markPoi(const char* label) {
    const nmea::Fix& f = gps::fix();
    if (!f.valid || !f.hasDate || !f.hasTime) return false;  // need a position with a real timestamp
    if (!sdcard::mount()) return false;
    SD.mkdir(files::kFolder);
    const char* poiPath = "/mantis/poi.csv";
    const bool isNew = !SD.exists(poiPath);
    File pf = SD.open(poiPath, FILE_APPEND);
    if (!pf) return false;
    if (isNew) pf.print("latitude,longitude,altitude_m,utc,label\r\n");
    pf.printf("%.6f,%.6f,%d,%04u-%02u-%02u %02u:%02u:%02u,%s\r\n", f.lat, f.lon,
              static_cast<int>(f.altitude), static_cast<unsigned>(f.year), static_cast<unsigned>(f.month),
              static_cast<unsigned>(f.day), static_cast<unsigned>(f.hour), static_cast<unsigned>(f.minute),
              static_cast<unsigned>(f.second), label ? label : "POI");
    pf.close();
    return true;
}

void poll() {
    if (!g_running) return;
    if (c5::available()) {
        const uint32_t done = c5::wifiDoneMs();
        if (done == g_lastC5Done) return;  // the C5's next sweep is not in yet
        g_lastC5Done = done;
        sweepAndLog();
        c5::requestWifi();  // ask the C5 for the next sweep
        return;
    }
    wifiscan::poll();
    const uint32_t pass = wifiscan::passes();
    if (pass == g_lastPass) return;  // sweep the table once per completed scan pass
    g_lastPass = pass;
    sweepAndLog();
}

}  // namespace wardrive

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdZone(int argc, const char* const argv[], Output& out) {
    if (argc >= 6 && equalsIgnoreCase(argv[2], "add")) {
        if (wardrive::addZone(atof(argv[3]), atof(argv[4]), static_cast<float>(atof(argv[5]))))
            out.println("  exclusion zone added");
        else out.println("  the zone list is full");
        return;
    }
    if (argc >= 4 && equalsIgnoreCase(argv[2], "here")) {
        const nmea::Fix& f = gps::fix();
        if (!f.valid) {
            out.println("  no GPS fix: cannot centre a zone here");
            return;
        }
        if (wardrive::addZone(f.lat, f.lon, static_cast<float>(atof(argv[3]))))
            out.println("  exclusion zone added at the current position");
        else out.println("  the zone list is full");
        return;
    }
    if (argc >= 3 && equalsIgnoreCase(argv[2], "clear")) {
        wardrive::clearZones();
        out.println("  exclusion zones cleared");
        return;
    }
    const int n = wardrive::zoneCount();
    out.printf("  %d exclusion zone(s):\r\n", n);
    for (int i = 0; i < n; ++i) {
        double la, lo;
        float r;
        wardrive::zoneAt(i, la, lo, r);
        out.printf("   %.6f, %.6f  r=%d m\r\n", la, lo, static_cast<int>(r));
    }
    out.println("  'wardrive zone add <lat> <lon> <radius_m>' | 'zone here <radius_m>' | 'zone clear'");
}

void cmdWardrive(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2 && equalsIgnoreCase(argv[1], "stop")) {
        wardrive::stop();
        out.println("  stopped and saved");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "zone")) {
        cmdZone(argc, argv, out);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "poi")) {
        const char* label = argc >= 3 ? argv[2] : "POI";
        if (wardrive::markPoi(label)) out.printf("  POI marked: %s\r\n", label);
        else out.println("  no GPS fix (or no SD card): cannot mark a POI");
        return;
    }
    if (!wardrive::running()) wardrive::start();
    if (!wardrive::running()) {
        out.println("  could not start: need an SD card (and GPS + Wi-Fi)");
        return;
    }
    out.printf("  logging to %s: %d access point(s)", wardrive::path(), wardrive::logged());
    if (wardrive::inExclusion()) out.print(" - in an exclusion zone (paused)");
    else if (!gps::fix().valid) out.print(" - waiting for a GPS fix to tag");
    out.println("");
    out.println("  stop | zone [...] | poi [label]");
}

class WardriveTool : public Tool {
public:
    const char* id() const override { return "wardrive"; }
    const char* title() const override { return "Wardrive"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24 | hal::CapGps | hal::CapSdCard; }

    void begin(CommandTable& commands) override {
        commands.add({"wardrive", "[stop | zone ... | poi [label]]",
                      "Log Wi-Fi access points with GPS position (WiGLE CSV)", cmdWardrive, this});
    }
    void loop() override { wardrive::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::WardriveTool;
MANTIS_TOOL(WardriveTool)
