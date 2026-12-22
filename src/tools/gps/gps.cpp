// Mantis - tool "gps": position and UTC time from a NEO-6M. See gps.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "gps.h"

#include <Arduino.h>
#include <HardwareSerial.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/clock.h"
#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "zones.h"

namespace mantis {

namespace gps {

namespace {

HardwareSerial g_uart(1);          // UART1 of the ESP32 (UART0 is the USB console)
nmea::Parser g_parser;
bool g_begun = false;
uint32_t g_lastByteMs = 0;
uint32_t g_lastFixMs = 0;
uint32_t g_sentences = 0;
uint32_t g_lastLogMs = 0;
bool g_everFixed = false;
bool g_asleep = false;

// UBX-RXM-PMREQ: put the receiver into backup (lowest power) until woken. Payload = duration U4
// (0 = infinite) + flags X4 (bit 1 = backup). The last two bytes are the 8-bit Fletcher checksum
// over class..payload. Needs the TX pin wired (S3 -> module RX).
constexpr uint8_t kUbxPmreqBackup[] = {
    0xB5, 0x62, 0x02, 0x41, 0x08, 0x00,              // sync, class/id, length 8
    0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,  // duration 0, flags = backup
    0x4D, 0x3B,                                       // checksum
};

}  // namespace

void begin() {
    const hal::GpsDef& d = hal::board().gps;
    if (d.rx == hal::kNoPin) return;                 // not wired on this board
    g_uart.begin(d.baud, SERIAL_8N1, d.rx, d.tx);    // tx may be kNoPin (-1): read only
    g_begun = true;
    MLOGI("gps", "NEO-6M on UART rx=%d tx=%d @ %u baud", d.rx, d.tx, static_cast<unsigned>(d.baud));
}

void poll() {
    if (!g_begun) return;
    // Read whatever is waiting; feeding a byte is cheap and never blocks.
    for (int guard = 0; guard < 512 && g_uart.available() > 0; ++guard) {
        const char c = static_cast<char>(g_uart.read());
        g_lastByteMs = millis();
        if (g_parser.feed(c)) {
            ++g_sentences;
            if (g_parser.fix().valid) {
                g_lastFixMs = millis();
                g_everFixed = true;
            }
        }
    }
    // Periodic diagnostics (only with 'log debug'): shows whether the antenna hears the sky.
    const uint32_t now = millis();
    if (now - g_lastLogMs >= 5000) {
        g_lastLogMs = now;
        if (!receiving()) {
            MLOGD("gps", "no NMEA bytes in the last 2 s - check module TX -> GPIO and power");
        } else {
            const nmea::Fix& f = g_parser.fix();
            MLOGD("gps", "sentences=%u inView=%u bestSNR=%udB satUsed=%u quality=%u valid=%d",
                  static_cast<unsigned>(g_sentences), f.inView, f.bestSnr, f.satellites, f.quality,
                  f.valid ? 1 : 0);
        }
    }
}

bool begun() { return g_begun; }
bool receiving() { return g_begun && g_lastByteMs != 0 && (millis() - g_lastByteMs) < 2000; }
bool everFixed() { return g_everFixed; }
uint32_t sinceFixMs() { return g_everFixed ? (millis() - g_lastFixMs) : 0; }
uint32_t sentences() { return g_sentences; }
const nmea::Fix& fix() { return g_parser.fix(); }

bool syncClock() {
    const nmea::Fix& f = g_parser.fix();
    if (!f.valid) return false;
    const time_t utc = nmea::toUnixUtc(f);
    if (utc == static_cast<time_t>(-1)) return false;
    return clock::setUtc(utc);
}

void sleep() {
    if (!g_begun) return;
    if (hal::board().gps.tx == hal::kNoPin) {  // no wire to the module's RX: cannot command it
        MLOGW("gps", "no TX pin wired (S3 -> GPS RX): cannot put the module to sleep");
        return;
    }
    g_uart.write(kUbxPmreqBackup, sizeof(kUbxPmreqBackup));
    g_uart.flush();
    g_asleep = true;
    MLOGI("gps", "backup mode requested (UBX-RXM-PMREQ)");
}

void wake() {
    if (!g_begun) return;
    g_uart.write(static_cast<uint8_t>(0xFF));  // any edge on the module's RX brings it out of backup
    g_uart.flush();
    g_asleep = false;
    MLOGI("gps", "wake pulse sent");
}

bool asleep() { return g_asleep; }

void setBaud(uint32_t baud) {
    const hal::GpsDef& d = hal::board().gps;
    if (d.rx == hal::kNoPin) return;
    g_uart.end();
    g_uart.begin(baud, SERIAL_8N1, d.rx, d.tx);
    g_begun = true;
    g_lastByteMs = 0;
    g_sentences = 0;
    g_asleep = false;
    MLOGI("gps", "UART re-opened at %u baud", static_cast<unsigned>(baud));
}

int rawSample(uint8_t* buf, int cap, uint32_t ms) {
    if (!g_begun || buf == nullptr || cap <= 0) return 0;
    int n = 0;
    const uint32_t start = millis();
    while (n < cap && millis() - start < ms) {
        if (g_uart.available() > 0) {
            buf[n++] = static_cast<uint8_t>(g_uart.read());
            g_lastByteMs = millis();  // count this as "receiving" too
        }
    }
    return n;
}

}  // namespace gps

// ---- console ----------------------------------------------------------------------------------

namespace {

// `gps zone [here [m] [name] | name <n> <name> | del <n> | clear]`: list the exclusion zones, add one
// centred here, name one, remove one, remove all. As on the screen, adding needs a GPS fix (a zone is
// centred where you are); the rest does not.
void cmdZone(int argc, const char* const argv[], Output& out) {
    const nmea::Fix& f = gps::fix();
    const bool fixed = gps::receiving() && f.valid;
    const char* sub = argc >= 3 ? argv[2] : "";
    char nm[zones::kNameMax + 1];
    if (equalsIgnoreCase(sub, "here")) {
        if (!fixed) {
            out.println("  no GPS fix: a zone is added only with a fix");
            return;
        }
        // An optional radius, then an optional name: "here", "here 150", "here Home", "here 150 Home".
        int k = 3;
        float r = zones::kDefaultRadius;
        if (argc > k && argv[k][0] >= '0' && argv[k][0] <= '9') r = static_cast<float>(atof(argv[k++]));
        if (r < 10.0f || r > 5000.0f) {
            out.println("  radius: 10-5000 m");
            return;
        }
        if (!zones::add(f.lat, f.lon, r, argc > k ? argv[k] : "")) {
            out.printf("  the zone list is full (%d)\r\n", zones::kMax);
            return;
        }
        zones::name(zones::count() - 1, nm, sizeof(nm));
        out.printf("  zone %s added here, %d m\r\n", nm, static_cast<int>(r));
        return;
    }
    const int sel = argc >= 4 ? atoi(argv[3]) : 0;
    if ((equalsIgnoreCase(sub, "del") || equalsIgnoreCase(sub, "name")) && (sel < 1 || sel > zones::count())) {
        out.println("  no such zone (see gps zone)");
        return;
    }
    if (equalsIgnoreCase(sub, "name")) {
        if (argc < 5) {
            out.println("  usage: gps zone name <n> <name>");
            return;
        }
        zones::rename(sel - 1, argv[4]);
        zones::name(sel - 1, nm, sizeof(nm));
        out.printf("  zone %d is now %s\r\n", sel, nm);
        return;
    }
    if (equalsIgnoreCase(sub, "del")) {
        zones::name(sel - 1, nm, sizeof(nm));
        zones::remove(sel - 1);
        out.printf("  zone %s removed\r\n", nm);
        return;
    }
    if (equalsIgnoreCase(sub, "clear")) {
        zones::clear();
        out.println("  all zones removed");
        return;
    }
    const int n = zones::count();
    out.printf("  %d exclusion zone(s), up to %d\r\n", n, zones::kMax);
    const int here = fixed ? zones::inside(f.lat, f.lon) : -1;
    for (int i = 0; i < n; ++i) {
        double la = 0, lo = 0;
        float r = 0;
        zones::at(i, la, lo, r);
        zones::name(i, nm, sizeof(nm));
        out.printf("   %d: %-15s %.6f, %.6f  r=%d m", i + 1, nm, la, lo, static_cast<int>(r));
        if (fixed)
            out.printf("  %d m away%s", static_cast<int>(zones::distanceTo(i, f.lat, f.lon)),
                       i == here ? "  (you are here)" : "");
        out.println("");
    }
    out.println("  gps zone here [m] [name] (needs a GPS fix) | name <n> <name> | del <n> | clear");
}

void cmdGps(int argc, const char* const argv[], Output& out, void*) {
    if (!gps::begun()) {
        out.println("  GPS pins are not assigned on this board");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "zone")) {
        cmdZone(argc, argv, out);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "time")) {
        if (gps::syncClock()) out.println("  clock set from GPS (UTC; shown in your time zone)");
        else out.println("  no valid fix yet: cannot set the clock");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "sleep")) {
        gps::sleep();
        out.println("  GPS -> backup mode (needs S3 GPIO 8 -> module RX wired)");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "wake")) {
        gps::wake();
        out.println("  wake pulse sent; the module reacquires over the next seconds");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "baud")) {
        if (argc < 3) {
            out.println("  usage: gps baud <rate>   (e.g. 9600, 38400, 57600, 115200)");
            return;
        }
        const uint32_t b = static_cast<uint32_t>(strtoul(argv[2], nullptr, 10));
        gps::setBaud(b);
        out.printf("  GPS UART re-opened at %lu baud; run 'gps' or 'gps raw' to check\r\n",
                   static_cast<unsigned long>(b));
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "raw")) {  // dump the raw bytes: NMEA ($..), UBX (B5 62) or garbage
        uint8_t buf[64];
        const int n = gps::rawSample(buf, sizeof(buf), 700);
        out.printf("  %d raw bytes in 700 ms\r\n", n);
        char hex[3 * 64 + 1];
        char asc[64 + 1];
        int hp = 0;
        for (int i = 0; i < n; ++i) hp += snprintf(hex + hp, sizeof(hex) - hp, "%02X ", buf[i]);
        for (int i = 0; i < n; ++i) asc[i] = (buf[i] >= 32 && buf[i] < 127) ? static_cast<char>(buf[i]) : '.';
        asc[n > 0 ? n : 0] = '\0';
        if (n <= 0) hex[0] = '\0';
        out.printf("  hex: %s\r\n", hex);
        out.printf("  asc: %s\r\n", asc);
        return;
    }
    if (!gps::receiving()) {
        out.println("  no data from the module (check wiring and baud)");
        return;
    }
    const nmea::Fix& f = gps::fix();
    out.printf("  sentences %u, in view %u (best SNR %u dB), used %u, ",
               static_cast<unsigned>(gps::sentences()), f.inView, f.bestSnr, f.satellites);
    if (!f.valid) {
        if (f.inView == 0)
            out.println("no satellites in view yet - antenna flat to open sky, give it minutes");
        else
            out.println("acquiring: satellites in view but no fix yet - keep still under open sky");
        return;
    }
    out.printf("fix q%u\r\n", f.quality);
    out.printf("  lat %.6f  lon %.6f  alt %.0f m\r\n", f.lat, f.lon, static_cast<double>(f.altitude));
    out.printf("  speed %.1f kn  course %.1f deg  hdop %.1f\r\n", static_cast<double>(f.speedKnots),
               static_cast<double>(f.courseDeg), static_cast<double>(f.hdop));
    if (f.hasDate || f.hasTime) {
        out.printf("  UTC %04u-%02u-%02u %02u:%02u:%02u\r\n", f.year, f.month, f.day, f.hour, f.minute,
                   f.second);
    }
}

class GpsTool : public Tool {
public:
    const char* id() const override { return "gps"; }
    const char* title() const override { return "GPS"; }
    ToolCategory category() const override { return ToolCategory::Sensors; }
    uint32_t requiredCaps() const override { return hal::CapGps; }

    void begin(CommandTable& commands) override {
        gps::begin();
        commands.add({"gps", "[time|sleep|wake|raw|baud <n>|zone [here [m] [name]|name <n> <name>|del <n>|clear]]",
                      "Show the GPS fix; 'time' sets the clock; 'sleep'/'wake' power-save; 'raw' dumps "
                      "incoming bytes; 'baud <n>' re-opens the UART at <n>; 'zone' lists or changes the "
                      "exclusion zones",
                      cmdGps, this});
    }
    void loop() override { gps::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::GpsTool;
MANTIS_TOOL(GpsTool)
