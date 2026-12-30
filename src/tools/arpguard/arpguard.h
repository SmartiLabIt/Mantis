// Mantis - tool "arpwatch": watch the wire for the signs of an ARP man-in-the-middle.
//
// Passive. It taps the received ARP frames and feeds each (IP, MAC) pair to the detector in
// lib/MantisCore (mantis_arpwatch): it learns the bindings on the network and raises an alert when a
// known IP moves to a new MAC, or one MAC starts claiming several IPs - the signatures of the ARP
// poisoning the arpmitm tool does. Run it on a second device to catch a man-in-the-middle in the act.
// Receive only. Shared code: net/ethl2 and lib/MantisCore (mantis_arp, mantis_arpwatch).
// Guide: docs/tools/arpwatch.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::arpguard {

struct Alert {
    uint8_t ip[4];
    uint8_t mac[6];
    uint8_t kind;  // 1 = a known IP changed MAC, 2 = one MAC claims several IPs
};

void start(char* status, size_t statusSize);  // begin watching (the link must be up)
void stop();
bool running();
// The master's side, when the W5500 is on the C5: the C5 could not start the watch (no cable, no DHCP
// address...); running() turns false and problem() says why, until the next start().
void failed(const char* why);
const char* problem();

int bindingCount();  // how many IP->MAC bindings are being watched
int alertCount();    // how many alerts have been raised
int recentAlerts(Alert* out, int max);  // copies the most recent alerts (newest first); returns count
void clear();

// Mirror the C5's arpwatch state (the master ingests the snapshot the C5 streams over the link when
// the W5500 is on the C5), so the Threats-style screen renders the C5's state unchanged. alerts[] is
// newest-first.
void ingestSnapshot(int bindings, int alertTotal, const Alert* alerts, int n);

}  // namespace mantis::arpguard
