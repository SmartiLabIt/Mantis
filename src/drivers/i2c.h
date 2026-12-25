// Mantis - the I2C bus of the board (real-time clock, sensors).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::i2c {

// Starts the bus on the pins of the board profile. False if the profile has no I2C pins.
bool begin();
bool ready();
// Whether the bus is usable, for the Diagnostics screen: started, and SDA and SCL idle high. A missing
// pull-up, a short or a device that holds a line low reads low.
bool linesIdle();

// True if a device answers at `address` (7 bits).
bool present(uint8_t address);

// Fills `found` with the addresses that answer, from 0x08 to 0x77; returns how many.
int scan(uint8_t* found, int max);

// Name of the usual part at an address, or "" if unknown.
const char* knownDevice(uint8_t address);

// Register access: `reg` then the bytes. False on any bus error.
bool read(uint8_t address, uint8_t reg, uint8_t* data, size_t len);
bool write(uint8_t address, uint8_t reg, const uint8_t* data, size_t len);

}  // namespace mantis::i2c
