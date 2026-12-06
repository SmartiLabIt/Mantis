// Mantis - hardware abstraction layer.
//
// The only place that knows which board the firmware runs on. Tools ask the HAL what is
// available (has()) and where (board()), never use pin numbers or chip macros themselves.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "board_def.h"

namespace mantis::hal {

// Sets up the pins of the board, starts the I2C bus and looks for the parts found at run time
// (PSRAM, real-time clock). Called once, at start.
void begin();

// The profile of the board this firmware was built for.
const BoardDef& board();

// Capabilities: those of the profile, plus the ones found at run time (PSRAM).
uint32_t caps();
inline bool has(uint32_t mask) { return (caps() & mask) == mask; }

// True if the pin belongs to the flash, the PSRAM or the USB, and must not be wired.
bool isReserved(int pin);

const char* chipName(Chip chip);

// Writes the names of the capabilities in `mask`, separated by ", ", into `buf`.
void capsToText(uint32_t mask, char* buf, unsigned size);

struct SystemInfo {
    const char* model;          // "ESP32-S3"
    uint16_t revision;          // major * 100 + minor
    uint8_t cores;
    uint32_t cpuMhz;
    uint32_t flashBytes;
    uint32_t psramBytes;
    uint32_t psramFreeBytes;
    uint32_t heapFreeBytes;
    uint32_t heapMinFreeBytes;  // the lowest since start
    uint8_t mac[6];             // Wi-Fi station MAC address
    const char* resetReason;
    const char* idfVersion;
    uint64_t uptimeMs;
};

SystemInfo systemInfo();

// Status LED, if the board has one: no effect otherwise.
void setLed(bool on);

[[noreturn]] void restart();

}  // namespace mantis::hal
