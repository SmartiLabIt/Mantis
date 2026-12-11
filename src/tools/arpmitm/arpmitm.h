// Mantis - tool "arpmitm": a targeted ARP man-in-the-middle of one host on the wired network.
//
// On a network you own or are authorized to test, it places itself between ONE host and the gateway:
// it tells the host that the gateway is at Mantis's MAC and tells the gateway that the host is at
// Mantis's MAC (ARP cache poisoning), then relays the frames between them so their traffic flows
// through Mantis without the connection dropping. It counts the frames each way. On stop it sends the
// correct ARP mappings back (heals the caches), so the host and the gateway talk directly again.
//
// It targets ONE host, not the segment: no broadcast poisoning, no cutting the host off (the relay
// keeps it working). The host picker is the ethhosts tool; the detection side is arpwatch. Shared
// code: net/ethl2 (raw L2) and lib/MantisCore (mantis_arp).
//
// Capturing the relayed traffic to the SD card is not possible here: the W5500 and the SD share the
// SPI bus, so the card is unmounted while Ethernet is up. That is a job for the two-board build.
// Guide: docs/tools/arpmitm.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::arpmitm {

struct Stats {
    uint32_t toGateway = 0;  // frames relayed from the host toward the gateway
    uint32_t toHost = 0;     // frames relayed from the gateway toward the host
};

// Start the man-in-the-middle of victimIp: resolve the host and gateway MACs, then poison and relay.
// The Ethernet link must be up. Blocks about a second while it resolves. Writes a short result into
// status. Returns true if it is now running.
bool start(const uint8_t victimIp[4], char* status, size_t statusSize);

// Stop: heal the caches and stop relaying. Safe to call when not running.
void stop(char* status, size_t statusSize);

bool running();
const uint8_t* victimIp();
const uint8_t* victimMac();
const uint8_t* gatewayIp();
const uint8_t* gatewayMac();
const Stats& stats();

// Mirror the C5's MITM state (the master ingests the snapshot the C5 streams over the link when the
// W5500 is on the C5), so the ARP MITM screen renders the C5's state unchanged.
void ingestSnapshot(bool running, const uint8_t victimIp[4], const uint8_t victimMac[6],
                    const uint8_t gwIp[4], const uint8_t gwMac[6], const Stats& s);

}  // namespace mantis::arpmitm
