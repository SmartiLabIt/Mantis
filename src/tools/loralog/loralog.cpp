// Mantis - tool "loralog": the LoRa Logger. See loralog.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "loralog.h"

#include <Arduino.h>
#include <SD.h>

#include <cmath>
#include <cstdio>
#include <ctime>

#include "core/clock.h"
#include "core/files.h"
#include "core/keepawake.h"
#include "core/log.h"
#include "core/tool.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "mantis_geo.h"
#include "tools/gps/gps.h"
#include "tools/link/link.h"
#include "tools/wardrive/wardrive.h"

namespace mantis {

namespace loralog {

namespace {

constexpr uint32_t kRowMs = 2000;      // one activity row every 2 s
constexpr uint32_t kFlushMs = 3000;    // at most 3 s of rows lost if the card is pulled or power fails
constexpr uint32_t kFreshMs = 3000;    // an activity row needs a status from the C5 newer than this

// One header for both row types: an activity row leaves the packet columns empty and the other way round.
const char kHeader[] =
    "utc,latitude,longitude,altitude_m,satellites,type,freq_mhz,sf,sync,"
    "rssi_dbm,floor_dbm,peak_dbm,busy_pct,sf_in_use,sf_readable,snr_db,length,crc_ok,payload_hex\r\n";

bool g_running = false;
File g_file;
char g_path[64] = "";
uint32_t g_hz = 0;
uint8_t g_sf = 0;  // 0 = Auto
uint8_t g_sync = 0x12;
uint32_t g_startMs = 0, g_lastRowMs = 0, g_lastFlushMs = 0;
uint32_t g_activity = 0, g_packets = 0;
bool g_positioned = false, g_inExclusion = false;

// UTC as 2026-12-22T20:31:05Z: from the GPS when it has the date and time, else from the system clock
// if it is set, else empty.
void utcNow(char* out, size_t n) {
    out[0] = '\0';
    const nmea::Fix& f = gps::fix();
    if (gps::begun() && gps::receiving() && f.hasDate && f.hasTime) {
        snprintf(out, n, "%04u-%02u-%02uT%02u:%02u:%02uZ", f.year, f.month, f.day, f.hour, f.minute, f.second);
        return;
    }
    if (clock::valid()) {
        const time_t t = time(nullptr);
        struct tm u;
        gmtime_r(&t, &u);
        strftime(out, n, "%Y-%m-%dT%H:%M:%SZ", &u);
    }
}

// The four position columns, "lat,lon,alt,sats". Empty with no fix; inside a Wardrive exclusion zone the
// position is left out and only the satellite count stays.
void position(char* out, size_t n) {
    const nmea::Fix& f = gps::fix();
    g_positioned = false;
    g_inExclusion = false;
    if (!(gps::begun() && gps::receiving() && f.valid)) {
        snprintf(out, n, ",,,");
        return;
    }
    for (int i = 0; i < wardrive::zoneCount(); ++i) {
        double lat = 0, lon = 0;
        float radius = 0;
        wardrive::zoneAt(i, lat, lon, radius);
        if (geo::withinRadius(f.lat, f.lon, lat, lon, radius)) {
            g_inExclusion = true;
            snprintf(out, n, ",,,%u", f.satellites);
            return;
        }
    }
    snprintf(out, n, "%.6f,%.6f,%d,%u", f.lat, f.lon, static_cast<int>(lroundf(f.altitude)), f.satellites);
    g_positioned = true;
}

void sfText(char* out, size_t n) {
    if (g_sf == 0) snprintf(out, n, "auto");
    else snprintf(out, n, "%u", g_sf);
}

// The SFs set in a mask (bit i = SF 7 + i), as "7 9".
void sfList(uint16_t mask, char* out, size_t n) {
    out[0] = '\0';
    size_t k = 0;
    for (int i = 0; i < 6 && k + 4 < n; ++i)
        if (mask & (1u << i)) k += static_cast<size_t>(snprintf(out + k, n - k, k ? " %d" : "%d", 7 + i));
}

void writeActivity(uint32_t now) {
    const uint32_t ms = c5::loraStatusMs();
    if (ms == 0 || now - ms > kFreshMs) return;  // the receive is not answering: no reading to write
    const link::LoraStatus& s = c5::loraStatus();
    if (!s.present || s.rssiNow >= 0) return;   // no radio, or no reading yet (0 = none)
    char utc[24], pos[64], sf[8], inUse[24] = "", readable[24] = "";
    utcNow(utc, sizeof(utc));
    position(pos, sizeof(pos));
    sfText(sf, sizeof(sf));
    if (g_sf == 0) {
        sfList(s.seenMask, inUse, sizeof(inUse));
        sfList(s.decodedMask, readable, sizeof(readable));
    }
    char line[200];
    const int k = snprintf(line, sizeof(line), "%s,%s,activity,%.3f,%s,0x%02X,%d,%d,%d,%u,%s,%s,,,,\r\n", utc,
                           pos, g_hz / 1000000.0, sf, g_sync, s.rssiNow, s.rssiFloor, s.rssiPeak, s.busyPct,
                           inUse, readable);
    if (k > 0 && k < static_cast<int>(sizeof(line))) {
        g_file.write(reinterpret_cast<const uint8_t*>(line), static_cast<size_t>(k));
        ++g_activity;
    }
}

// Every packet from the C5, with its whole payload (the link calls this as it reads the packet).
void onPacket(const c5::LoraPktInfo& pk, const uint8_t* payload, uint8_t len) {
    if (!g_running || !g_file) return;
    char utc[24], pos[64], sf[8];
    utcNow(utc, sizeof(utc));
    position(pos, sizeof(pos));
    sfText(sf, sizeof(sf));
    static char line[96 + 64 + 2 * 255 + 4];  // prefix + position + hex of the largest payload + CRLF
    int k = snprintf(line, sizeof(line), "%s,%s,packet,%.3f,%s,0x%02X,%d,,,,,,%d,%u,%u,", utc, pos,
                     g_hz / 1000000.0, sf, g_sync, pk.rssi, pk.snr, pk.len, pk.crcOk);
    if (k <= 0 || k >= static_cast<int>(sizeof(line))) return;
    for (uint8_t b = 0; b < len && k + 3 < static_cast<int>(sizeof(line)); ++b)
        k += snprintf(line + k, sizeof(line) - static_cast<size_t>(k), "%02X", payload[b]);
    if (k + 2 < static_cast<int>(sizeof(line))) {
        line[k++] = '\r';
        line[k++] = '\n';
    }
    g_file.write(reinterpret_cast<const uint8_t*>(line), static_cast<size_t>(k));
    ++g_packets;
}

}  // namespace

bool start(uint32_t hz, uint8_t sf, uint8_t sync) {
    if (g_running) return true;
    if (!c5::available()) return false;  // the radio is driven over the link
    if (!sdcard::mount()) {
        MLOGW("loralog", "no SD card: cannot log");
        return false;
    }
    if (!files::newPathIn("lora", "log", "csv", g_path, sizeof(g_path))) {
        MLOGW("loralog", "could not make a file path");
        g_path[0] = '\0';
        return false;
    }
    g_file = SD.open(g_path, FILE_WRITE);
    if (!g_file) {
        MLOGW("loralog", "could not open %s", g_path);
        g_path[0] = '\0';
        return false;
    }
    g_file.print(kHeader);
    g_file.flush();
    g_hz = hz;
    g_sf = sf;
    g_sync = sync;
    g_activity = 0;
    g_packets = 0;
    g_startMs = g_lastRowMs = g_lastFlushMs = millis();
    g_running = true;
    c5::setLoraPacketSink(&onPacket);
    keepawake::hold(&g_running);  // a walk with the screen untouched must not stand the device by
    MLOGI("loralog", "logging to %s", g_path);
    return true;
}

void stop() {
    if (!g_running) return;
    g_running = false;
    c5::setLoraPacketSink(nullptr);
    keepawake::release(&g_running);
    g_file.flush();
    g_file.close();
    MLOGI("loralog", "stopped: %lu activity and %lu packet rows in %s", static_cast<unsigned long>(g_activity),
          static_cast<unsigned long>(g_packets), g_path);
}

bool running() { return g_running; }

void poll() {
    if (!g_running) return;
    const uint32_t now = millis();
    if (now - g_lastRowMs >= kRowMs) {
        g_lastRowMs = now;
        writeActivity(now);
    }
    if (now - g_lastFlushMs >= kFlushMs) {
        g_lastFlushMs = now;
        g_file.flush();
    }
}

const char* path() { return g_path; }
uint32_t activityRows() { return g_activity; }
uint32_t packetRows() { return g_packets; }
uint32_t elapsedS() { return g_running ? (millis() - g_startMs) / 1000 : 0; }
bool positioned() { return g_positioned; }
bool inExclusion() { return g_inExclusion; }

}  // namespace loralog

namespace {

class LoraLogTool : public Tool {
public:
    const char* id() const override { return "loralog"; }
    const char* title() const override { return "LoRa Logger"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora | hal::CapSdCard; }
    void begin(CommandTable&) override {}
    void loop() override { loralog::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::LoraLogTool;
MANTIS_TOOL(LoraLogTool)
