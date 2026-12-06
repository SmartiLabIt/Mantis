// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "rtc.h"

#include <stdint.h>

#include "drivers/i2c.h"

namespace mantis::rtc {

namespace {

constexpr uint8_t kRegTime = 0x00;     // seconds .. year, 7 registers, BCD
constexpr uint8_t kRegControl = 0x0E;
constexpr uint8_t kRegStatus = 0x0F;
constexpr uint8_t kRegTemp = 0x11;
constexpr uint8_t kEosc = 0x80;        // control: oscillator stopped while on the coin cell
constexpr uint8_t kOsf = 0x80;         // status: the oscillator stopped at some point

bool g_found = false;

uint8_t fromBcd(uint8_t v) { return static_cast<uint8_t>((v >> 4) * 10 + (v & 0x0F)); }
uint8_t toBcd(int v) { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }

// Days from 1970-01-01 to a date of the proleptic Gregorian calendar (H. Hinnant's algorithm).
int64_t daysFromCivil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

}  // namespace

bool begin() {
    g_found = i2c::present(kAddress);
    if (g_found) {
        uint8_t control = 0;
        if (i2c::read(kAddress, kRegControl, &control, 1) && (control & kEosc)) {
            control &= static_cast<uint8_t>(~kEosc);  // keep counting on the coin cell
            i2c::write(kAddress, kRegControl, &control, 1);
        }
    }
    return g_found;
}

bool found() { return g_found; }

bool lostTime() {
    uint8_t status = 0;
    if (!i2c::read(kAddress, kRegStatus, &status, 1)) return true;
    return (status & kOsf) != 0;
}

bool read(time_t& utc) {
    if (!g_found) return false;
    uint8_t r[7];
    if (!i2c::read(kAddress, kRegTime, r, sizeof(r))) return false;
    if (lostTime()) return false;
    const int sec = fromBcd(r[0] & 0x7F);
    const int min = fromBcd(r[1] & 0x7F);
    int hour;
    if (r[2] & 0x40) {  // 12-hour mode, in case another program set it
        hour = fromBcd(r[2] & 0x1F) % 12 + ((r[2] & 0x20) ? 12 : 0);
    } else {
        hour = fromBcd(r[2] & 0x3F);
    }
    const unsigned day = fromBcd(r[4] & 0x3F);
    const unsigned month = fromBcd(r[5] & 0x1F);
    const int year = 2000 + fromBcd(r[6]) + ((r[5] & 0x80) ? 100 : 0);
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || min > 59 || sec > 59) return false;
    utc = static_cast<time_t>(daysFromCivil(year, month, day) * 86400 + hour * 3600 + min * 60 + sec);
    return true;
}

bool write(time_t utc) {
    if (!g_found) return false;
    struct tm t;
    gmtime_r(&utc, &t);
    const int year = t.tm_year + 1900;
    if (year < 2000 || year > 2199) return false;
    const uint8_t r[7] = {
        toBcd(t.tm_sec),
        toBcd(t.tm_min),
        toBcd(t.tm_hour),  // 24-hour mode
        static_cast<uint8_t>(t.tm_wday + 1),
        toBcd(t.tm_mday),
        static_cast<uint8_t>(toBcd(t.tm_mon + 1) | (year >= 2100 ? 0x80 : 0)),
        toBcd(year % 100),
    };
    if (!i2c::write(kAddress, kRegTime, r, sizeof(r))) return false;
    uint8_t status = 0;
    if (!i2c::read(kAddress, kRegStatus, &status, 1)) return false;
    status &= static_cast<uint8_t>(~kOsf);
    return i2c::write(kAddress, kRegStatus, &status, 1);
}

bool temperature(float& celsius) {
    if (!g_found) return false;
    uint8_t r[2];
    if (!i2c::read(kAddress, kRegTemp, r, sizeof(r))) return false;
    celsius = static_cast<int8_t>(r[0]) + (r[1] >> 6) * 0.25f;
    return true;
}

}  // namespace mantis::rtc
