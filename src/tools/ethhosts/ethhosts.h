// Mantis - tool "ethhosts": discover the hosts on the wired network with an ARP sweep.
//
// With the Ethernet link up, it sends an ARP "who has?" request to every address in the local
// subnet and collects the replies, so it lists the hosts that are up with their IP and MAC address.
// ARP is answered even by hosts that drop pings, so the sweep is quick and reliable on a LAN. It is
// the host picker for the targeted ARP man-in-the-middle to come. For a network you own or may test.
//
// Shared code: net/ethl2 (the raw layer-2 tap and transmit) and lib/MantisCore (mantis_arp, with
// host tests). The link is brought up through the ethernet tool (unmount the SD card first).
// Guide: docs/tools/ethhosts.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::ethhosts {

struct Host {
    uint8_t ip[4];
    uint8_t mac[6];
};

// Sweep the local subnet. The Ethernet link must be up. Blocks a few seconds. Returns the number of
// hosts found, or -1 if the link is not up.
int scan(char* status, size_t statusSize);

// The sweep in steps, for the C5's link loop, which must not block: sweepBegin() sets it up (false,
// with the reason in status, without an address on the wire); sweepStep() sends the next few ARP
// requests and returns true once both rounds are sent (a reply lost in the first is asked for again);
// kSettleMs later, sweepEnd() stops listening. scan() runs them in a row.
constexpr uint32_t kSettleMs = 1500;
bool sweepBegin(char* status, size_t statusSize);
bool sweepStep();
void sweepEnd();

int count();
const Host& at(int i);
void clear();

// Add a host to the table (dedup by IP), for the master to ingest the hosts the C5 streams over the
// link when the W5500 is on the C5. The C5 has already filtered to real hosts in the subnet.
void ingest(const uint8_t ip[4], const uint8_t mac[6]);

}  // namespace mantis::ethhosts
