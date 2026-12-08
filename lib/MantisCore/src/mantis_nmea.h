// Mantis - NMEA 0183 parser for the GPS module (u-blox NEO-6M), for wardriving and time.
//
// Pure C++, no hardware: the GPS tool reads bytes from the module's UART and feeds them here one at
// a time; this accumulates a sentence, checks its checksum and fills a Fix (position, altitude,
// satellites, speed, course, UTC date and time). It understands GGA (fix quality, altitude,
// satellites) and RMC (position, speed, course, date, with the valid flag) from any talker id
// (GP, GN, ...). Host tests: test/test_nmea.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

namespace mantis::nmea {

// One position/time solution, updated in place as sentences arrive.
struct Fix {
    bool valid = false;        // the position is usable (RMC status 'A', or GGA quality > 0)
    double lat = 0.0;          // decimal degrees, + north / - south
    double lon = 0.0;          // decimal degrees, + east / - west
    float altitude = 0.0f;     // metres above mean sea level (GGA)
    float hdop = 0.0f;         // horizontal dilution of precision (GGA; smaller is better)
    uint8_t quality = 0;       // GGA fix quality: 0 none, 1 GPS, 2 DGPS
    uint8_t satellites = 0;    // satellites used in the fix (GGA)
    uint8_t inView = 0;        // satellites in view (GSV): >0 means the antenna hears the sky
    uint8_t bestSnr = 0;       // highest C/N0 among the in-view satellites, dB (GSV)
    float speedKnots = 0.0f;   // ground speed, knots (RMC)
    float courseDeg = 0.0f;    // course over ground, degrees true (RMC)
    bool hasTime = false;
    uint8_t hour = 0, minute = 0, second = 0;   // UTC time (GGA/RMC)
    bool hasDate = false;
    uint16_t year = 0;         // UTC date (RMC), full year e.g. 2026
    uint8_t month = 0, day = 0;
};

class Parser {
public:
    // Feed one byte from the GPS UART. Returns true when it completed a checksum-valid sentence we
    // understand (GGA or RMC) and updated the fix.
    bool feed(char c);
    // Feed a block of bytes; returns how many understood sentences completed.
    int feed(const char* data, size_t len);

    // Parse one whole sentence line ("$GP...*hh", without the trailing CR/LF). Returns true if the
    // checksum is valid and it was a GGA or RMC sentence. Used by feed() and the host tests.
    bool parseSentence(const char* line);

    const Fix& fix() const { return fix_; }
    void reset();

    // True if `line` ("$...*hh") carries a valid NMEA checksum.
    static bool checksumOk(const char* line);

private:
    bool handle(const char* type, char* const* field, int fields);

    Fix fix_;
    char line_[100] = {};
    size_t len_ = 0;
    bool overflow_ = false;
    uint8_t gsvSnr_ = 0;  // best SNR accumulated across one GSV burst (reset at message 1)
};

// The UTC Unix time (seconds since 1970-01-01) of a fix's date and time, computed from the civil
// calendar (no library time zone involved), or (time_t)-1 if the fix has no date or no time.
time_t toUnixUtc(const Fix& f);

}  // namespace mantis::nmea
