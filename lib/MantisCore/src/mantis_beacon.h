// Mantis - decode iBeacon and Eddystone advertisements.
//
// Pure C++, no hardware: given the bytes of a BLE advertisement (the AD structures), it finds an
// iBeacon (Apple manufacturer data) or an Eddystone frame (service data for UUID 0xFEAA) and
// decodes it. The host tests check it (test/test_beacon).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::beacon {

enum class Type : uint8_t { None = 0, IBeacon, EddystoneUID, EddystoneURL, EddystoneTLM };

struct Beacon {
    Type type = Type::None;
    int8_t txPower = 0;        // measured power at 1 m (iBeacon, Eddystone UID/URL)
    // iBeacon
    uint8_t uuid[16] = {};
    uint16_t major = 0;
    uint16_t minor = 0;
    // Eddystone-UID
    uint8_t nid[10] = {};      // namespace
    uint8_t bid[6] = {};       // instance
    // Eddystone-URL
    char url[48] = "";
};

// Decode the first iBeacon or Eddystone frame in a BLE advertisement. `adv` points at the AD
// structures, `len` is their length. Returns a Beacon with type None if neither is present.
Beacon decode(const uint8_t* adv, uint8_t len);

const char* typeName(Type t);

}  // namespace mantis::beacon
