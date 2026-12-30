// Mantis - tool "ethscan": port-scan a host over the wired W5500 link.
//
// The wired counterpart of netscan. Once the Ethernet link is up (DHCP gave an address), it opens a
// TCP connection to each of a short list of common service ports on one host - the gateway by
// default - and reports the ones that answer, with the service name. It scans one host, not the
// whole subnet. For a network you own or are authorized to test.
//
// The link is brought up through the ethernet tool (which shares the SD card's SPI bus, so the card
// must be unmounted first). The probe and the port list are shared code: net/portscan and
// lib/MantisCore (mantis_ports), with host tests.
// Guide: docs/tools/ethscan.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::ethscan {

// Port-scan one host for the common services. The Ethernet link must be up. Blocks a few seconds.
// Fills the open-ports store (replacing what was there). Returns the number of open ports, or -1 if
// the link is not up or the host is empty.
int scanHost(const uint8_t ip[4], char* status, size_t statusSize);
// The scan in steps, for the C5's link loop, which must not block: scanBegin() sets it up (false,
// with the reason, without an address on the wire), scanStep() probes the next port and returns true
// when all are done. scanHost() runs them in a row.
bool scanBegin(const uint8_t ip[4], char* status, size_t statusSize);
bool scanStep();
int scanGateway(char* status, size_t statusSize);  // scans the gateway from the link info

// Bring the link up if needed, then scan the gateway. One blocking call for the screen's job.
bool scan(char* status, size_t statusSize);

// Results of the last port scan.
int openCount();
uint16_t openAt(int i);
const uint8_t* lastTarget();  // the host the last scan looked at
void clearPorts();

// Add an open port to the list, for the master to ingest the ports the C5 streams over the link when
// the W5500 is on the C5 (scanHost sets the target first).
void ingestPort(uint16_t port);

}  // namespace mantis::ethscan
