// Mantis - the common TCP ports a LAN scan probes, and the service name of a port.
//
// Pure C++, no hardware: the network scan tool opens a TCP connection to each of these ports on a
// host and reports the ones that answer, with the service name here. The host tests check it
// (test/test_ports).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::ports {

// The common ports a scan probes.
extern const uint16_t kCommon[];
int commonCount();

// The service name of a port, or "" if it is not one of the known ones.
const char* name(uint16_t port);

}  // namespace mantis::ports
