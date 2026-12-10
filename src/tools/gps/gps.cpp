// Mantis - tool "gps": position and UTC time from a NEO-6M. See gps.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "gps.h"

#include <Arduino.h>
#include <HardwareSerial.h>

#include <cmath>
#include <cstdio>

#include "core/clock.h"
#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"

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

}  // namespace gps

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdGps(int argc, const char* const argv[], Output& out, void*) {
    if (!gps::begun()) {
        out.println("  GPS pins are not assigned on this board");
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
        commands.add({"gps", "[time|sleep|wake]",
                      "Show the GPS fix; 'gps time' sets the clock; 'gps sleep'/'wake' power-save", cmdGps,
                      this});
    }
    void loop() override { gps::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::GpsTool;
MANTIS_TOOL(GpsTool)
