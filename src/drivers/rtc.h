// Mantis - DS3231 real-time clock on the I2C bus.
//
// The clock keeps UTC; the time zone is applied by core/clock. A coin cell on the module keeps it
// running while the board is off.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <time.h>

namespace mantis::rtc {

constexpr unsigned char kAddress = 0x68;

// True if the DS3231 answers. Call after i2c::begin().
bool begin();
bool found();

// UTC time. False if the clock does not answer or lost its time (it stopped: no coin cell, or
// never set): the value is then not to be trusted.
bool read(time_t& utc);
// Sets the clock and clears its "stopped" flag.
bool write(time_t utc);
// True if the clock stopped since it was last set.
bool lostTime();

// Temperature of the chip, in °C, with 0.25 °C steps.
bool temperature(float& celsius);

}  // namespace mantis::rtc
