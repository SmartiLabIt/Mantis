// Mantis - build a NetBIOS node-status (NBSTAT) query and read the name out of the reply.
//
// Pure C++, no hardware. NetBIOS over TCP/IP (the old Windows networking) answers a "node status"
// query on UDP 137 with the names a host holds - including its computer name. The wired service
// discovery sends this query to each host and reads the unique workstation name (name type 0x00) out
// of the reply, to put a Windows name next to an IP. Host tests cover it (test/test_netbios).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::netbios {

constexpr size_t kQueryLen = 50;  // the fixed NBSTAT "node status for *" query
constexpr uint16_t kPort = 137;

// Write the NBSTAT query into out (needs kQueryLen bytes). Returns the length, or 0 if cap too small.
size_t buildQuery(uint8_t* out, size_t cap);

// Read the unique workstation name (name entry of type 0x00, not a group) out of a node-status reply.
// Trims the trailing spaces. Returns true and fills name if one was found.
bool parseName(const uint8_t* reply, size_t len, char* name, size_t cap);

}  // namespace mantis::netbios
