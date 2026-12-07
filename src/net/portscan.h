// Mantis - a small TCP port prober shared by the network-scan tools.
//
// A non-blocking TCP connect to a port, with a timeout we control, over whatever interface lwIP
// routes the destination to - a joined Wi-Fi network (netscan) or the wired W5500 (ethscan). The
// list of ports and their service names is in lib/MantisCore (mantis_ports), with host tests.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::portscan {

// Probe one TCP port on a host. Returns true only if the connection is accepted (the port is open):
//   - connect succeeds          -> open
//   - connection refused (RST)  -> closed (host up), not open
//   - nothing within timeoutMs  -> filtered or host down, not open
bool probe(const uint8_t ip[4], uint16_t port, int timeoutMs);

// Probe the common service ports (mantis_ports) on a host. Writes the open ones into open[] (up to
// maxOpen) and returns how many were found. Blocks a few seconds.
int scanCommon(const uint8_t ip[4], uint16_t* open, int maxOpen, int timeoutMs);

}  // namespace mantis::portscan
