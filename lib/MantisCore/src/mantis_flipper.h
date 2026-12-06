// Mantis - recognise a Flipper Zero from its advertised Bluetooth LE name.
//
// Pure C++, no hardware: the BLE scanner keeps the local name a device advertises, and a Flipper
// Zero advertises "Flipper <name>" (the "Flipper" prefix is fixed in the stock firmware). The host
// tests check it (test/test_flipper).
//
// A name can be changed on custom firmware, and a Flipper is only seen while its Bluetooth is on
// and not connected, so this is a best-effort signature, not a certainty.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>

namespace mantis::flipper {

// True if `advName` is a Flipper Zero advertisement. When it matches, the unit name (the text after
// the "Flipper" prefix, trimmed) is copied into `unitName`, which may be empty.
bool match(const char* advName, char* unitName, size_t size);

}  // namespace mantis::flipper
