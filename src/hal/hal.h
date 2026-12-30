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

// Bits returned by readButtons(), one per navigation key.
enum Button : uint8_t {
    BtnUp = 1u << 0,
    BtnDown = 1u << 1,
    BtnOk = 1u << 2,
    BtnBack = 1u << 3,
    // RIGHT, on a board that wires it apart from OK. The UI passes it on with BtnOk set too, so RIGHT
    // opens and confirms like OK everywhere; only the on-screen keyboard moves right with it.
    BtnRight = 1u << 4,
};

// The navigation keys currently held, as a mask of Button bits. 0 when the board has no buttons
// (CapButtons off). Reads the raw pins; debounce and auto-repeat live in mantis::buttons.
uint8_t readButtons();

// Status LED, if the board has one: no effect otherwise.
void setLed(bool on);

[[noreturn]] void restart();

// Sets the board's drive strength (BoardDef::busPads) on an SPI bus's clock and data-out pads and on a
// chip-select. A no-op on a board that keeps the chip default. Call it after a driver (re)attaches the
// bus, as attaching may configure the pads again.
void busPads(const SpiBus& bus, int8_t cs);

}  // namespace mantis::hal
