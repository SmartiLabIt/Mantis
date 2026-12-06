// Mantis - tool "gatt": connect to a Bluetooth LE device and list its services.
//
// Mantis acts as a BLE central: it connects to one device (one you own or may test), reads its GATT
// services and characteristics, and disconnects. Unlike the other Bluetooth tools it transmits (a
// normal connection), so use it on your own devices. The UUID names and property formatting are in
// lib/MantisCore (mantis_gatt), with host tests. Guide: docs/tools/gatt.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::gatt {

// One line of the result: a service (level 0) or a characteristic under it (level 1).
struct Node {
    uint8_t level;        // 0 service, 1 characteristic
    char uuid[40];
    char name[24];        // adopted name of a standard UUID, else empty
    uint8_t props;        // characteristics only: Prop bits
};

// Connect to `addr` (6 bytes, `type` is its BLE address type), list its GATT, disconnect. Blocks
// until done or timed out; writes a short result into `status`. Returns true if it connected.
bool explore(const uint8_t* addr, uint8_t type, char* status, size_t statusSize);

int count();
const Node& node(int i);
bool busy();              // a connection is in progress

}  // namespace mantis::gatt
