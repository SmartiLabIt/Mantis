// Mantis - helpers for the GATT explorer: short UUIDs, the names of the standard ones, and the
// read/write/notify properties of a characteristic.
//
// Pure C++, no hardware. The device tool reads the services and characteristics from the Bluetooth
// stack; this file turns their UUIDs and properties into something readable. Host tests check it
// (test/test_gatt).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::gatt {

// If `uuid` is a 16-bit Bluetooth SIG UUID (either "180f" or the full
// "0000180f-0000-1000-8000-00805f9b34fb" form), return its 16-bit value, else 0.
uint16_t shortUuid(const char* uuid);

// The adopted name of a standard 16-bit service or characteristic UUID, or "" if unknown.
const char* uuidName(uint16_t uuid16);

// Characteristic property bits (built by the tool from the stack's can* flags).
enum Prop : uint8_t {
    PropBroadcast = 1 << 0,
    PropRead = 1 << 1,
    PropWriteNR = 1 << 2,
    PropWrite = 1 << 3,
    PropNotify = 1 << 4,
    PropIndicate = 1 << 5,
};

// A short string of the properties, e.g. "R W N". Empty if none.
void propsText(uint8_t props, char* buf, size_t size);

}  // namespace mantis::gatt
