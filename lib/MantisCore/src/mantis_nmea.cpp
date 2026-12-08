// Mantis - NMEA 0183 parser. See mantis_nmea.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_nmea.h"

#include <cstdlib>
#include <cstring>

namespace mantis::nmea {

namespace {

int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// Two decimal digits -> value (caller checks they are digits).
uint8_t two(const char* p) { return static_cast<uint8_t>((p[0] - '0') * 10 + (p[1] - '0')); }

bool digits(const char* p, int n) {
    for (int i = 0; i < n; ++i)
        if (p[i] < '0' || p[i] > '9') return false;
    return true;
}

// NMEA coordinate "ddmm.mmmm" / "dddmm.mmmm" + hemisphere -> signed decimal degrees.
double coord(const char* v, const char* hemi) {
    double raw = atof(v);
    int deg = static_cast<int>(raw / 100.0);
    double minutes = raw - deg * 100.0;
    double dd = deg + minutes / 60.0;
    if (hemi && (hemi[0] == 'S' || hemi[0] == 'W')) dd = -dd;
    return dd;
}

}  // namespace

bool Parser::checksumOk(const char* line) {
    if (!line || line[0] != '$') return false;
    const char* star = strchr(line, '*');
    if (!star) return false;
    uint8_t sum = 0;
    for (const char* p = line + 1; p < star; ++p) sum ^= static_cast<uint8_t>(*p);
    int hi = hexVal(star[1]), lo = hexVal(star[2]);
    if (hi < 0 || lo < 0) return false;
    return sum == static_cast<uint8_t>((hi << 4) | lo);
}

void Parser::reset() {
    fix_ = Fix{};
    len_ = 0;
    overflow_ = false;
    gsvSnr_ = 0;
}

bool Parser::feed(char c) {
    if (c == '$') {
        line_[0] = '$';
        len_ = 1;
        overflow_ = false;
        return false;
    }
    if (c == '\r' || c == '\n') {
        bool ok = false;
        if (len_ > 0 && !overflow_) {
            line_[len_] = '\0';
            ok = parseSentence(line_);
        }
        len_ = 0;
        overflow_ = false;
        return ok;
    }
    if (len_ == 0) return false;                     // waiting for the next '$'
    if (len_ >= sizeof(line_) - 1) {                 // runaway line: drop it
        overflow_ = true;
        return false;
    }
    line_[len_++] = c;
    return false;
}

int Parser::feed(const char* data, size_t len) {
    int n = 0;
    for (size_t i = 0; i < len; ++i)
        if (feed(data[i])) ++n;
    return n;
}

bool Parser::parseSentence(const char* line) {
    if (!checksumOk(line)) return false;

    // Copy the body (between '$' and '*') into a mutable buffer and split it on commas.
    const char* star = strchr(line, '*');
    size_t bodyLen = static_cast<size_t>(star - (line + 1));
    char work[100];
    if (bodyLen >= sizeof(work)) bodyLen = sizeof(work) - 1;
    memcpy(work, line + 1, bodyLen);
    work[bodyLen] = '\0';

    constexpr int kMaxFields = 24;
    char* field[kMaxFields];
    int fields = 0;
    field[fields++] = work;
    for (char* p = work; *p && fields < kMaxFields; ++p) {
        if (*p == ',') {
            *p = '\0';
            field[fields++] = p + 1;
        }
    }
    if (strlen(field[0]) < 5u) return false;         // "GPGGA": 2-char talker + 3-char type
    return handle(field[0] + 2, field, fields);
}

bool Parser::handle(const char* type, char* const* f, int n) {
    auto has = [&](int i) { return i < n && f[i][0] != '\0'; };

    if (strncmp(type, "GGA", 3) == 0) {
        if (n < 10) return false;
        if (has(1) && strlen(f[1]) >= 6u && digits(f[1], 6)) {
            fix_.hour = two(f[1]);
            fix_.minute = two(f[1] + 2);
            fix_.second = two(f[1] + 4);
            fix_.hasTime = true;
        }
        fix_.quality = has(6) ? static_cast<uint8_t>(atoi(f[6])) : 0;
        if (has(2) && has(4)) {
            fix_.lat = coord(f[2], f[3]);
            fix_.lon = coord(f[4], f[5]);
        }
        if (has(7)) fix_.satellites = static_cast<uint8_t>(atoi(f[7]));
        if (has(8)) fix_.hdop = static_cast<float>(atof(f[8]));
        if (has(9)) fix_.altitude = static_cast<float>(atof(f[9]));
        fix_.valid = fix_.quality > 0;
        return true;
    }

    if (strncmp(type, "RMC", 3) == 0) {
        if (n < 10) return false;
        if (has(1) && strlen(f[1]) >= 6u && digits(f[1], 6)) {
            fix_.hour = two(f[1]);
            fix_.minute = two(f[1] + 2);
            fix_.second = two(f[1] + 4);
            fix_.hasTime = true;
        }
        fix_.valid = has(2) && f[2][0] == 'A';
        if (fix_.valid && has(3) && has(5)) {
            fix_.lat = coord(f[3], f[4]);
            fix_.lon = coord(f[5], f[6]);
        }
        if (has(7)) fix_.speedKnots = static_cast<float>(atof(f[7]));
        if (has(8)) fix_.courseDeg = static_cast<float>(atof(f[8]));
        if (has(9) && strlen(f[9]) >= 6u && digits(f[9], 6)) {
            fix_.day = two(f[9]);
            fix_.month = two(f[9] + 2);
            fix_.year = static_cast<uint16_t>(2000 + two(f[9] + 4));
            fix_.hasDate = true;
        }
        return true;
    }

    if (strncmp(type, "GSV", 3) == 0) {
        // GSV: satellites in view (field 3) and, per 4-field satellite block, the C/N0 (SNR). A GSV
        // burst is several messages (message 1..N); keep the best SNR across the burst. On a
        // multi-GNSS receiver (GP/GL/GA bursts) inView/bestSnr reflect the last constellation seen;
        // the NEO-6M is GPS-only (GPGSV only), so this is exact for it.
        if (n < 4) return false;
        const int msgNum = atoi(f[2]);
        fix_.inView = static_cast<uint8_t>(atoi(f[3]));
        if (msgNum <= 1) gsvSnr_ = 0;              // first message of the burst: start fresh
        for (int base = 7; base < n; base += 4) {  // SNR is the 4th field of each satellite block
            if (f[base][0]) {
                const int snr = atoi(f[base]);
                if (snr > gsvSnr_) gsvSnr_ = static_cast<uint8_t>(snr);
            }
        }
        fix_.bestSnr = gsvSnr_;
        return true;
    }

    return false;
}

namespace {

// Days from 1970-01-01 to a proleptic-Gregorian y/m/d (Howard Hinnant's algorithm). Valid for 1970+.
long daysFromCivil(int y, unsigned m, unsigned d) {
    y -= (m <= 2);
    const long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? -3u : 9u)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097L + static_cast<long>(doe) - 719468L;
}

}  // namespace

time_t toUnixUtc(const Fix& f) {
    if (!f.hasDate || !f.hasTime) return static_cast<time_t>(-1);
    const long days = daysFromCivil(f.year, f.month, f.day);
    return static_cast<time_t>(days * 86400L + f.hour * 3600L + f.minute * 60L + f.second);
}

}  // namespace mantis::nmea
