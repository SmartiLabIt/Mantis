// Mantis - tool "lldp": which switch and which port you are plugged into, from LLDP and CDP.
//
// Passive. A managed switch (and many access points, IP phones and NASes) announces itself on each
// port every ~30 s with an LLDP (IEEE 802.1AB) or CDP (Cisco) frame. This listens for them - it puts
// the W5500 in receive-all-frames mode so the multicast reaches it - and shows the switch name, the
// port you are on, the VLAN and the switch's management address. Nobody else on the ESP32 does this.
// Receive only. Parsing is in lib/MantisCore (mantis_lldp), with host tests.
// Guide: docs/tools/lldp.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "mantis_lldp.h"

namespace mantis::neighbor {

void start(char* status, size_t statusSize);  // begin listening (the link must be up)
void stop();
bool running();
// The master's side, when the W5500 is on the C5: the C5 could not start the watch (no cable, no DHCP
// address...); running() turns false and problem() says why, until the next start().
void failed(const char* why);
const char* problem();

bool has();                         // a neighbour has been captured
const lldp::Neighbour& get();
uint32_t ageMs();                   // time since the last frame, for the "waiting" display
uint32_t framesSeen();              // frames the capture has seen (confirms the link is live)

// Mirror the C5's LLDP/CDP state (the master ingests the snapshot the C5 streams over the link when
// the W5500 is on the C5), so the Neighbor screen renders the C5's neighbour unchanged.
void ingestSnapshot(uint32_t framesSeen, bool has, const lldp::Neighbour& n);

}  // namespace mantis::neighbor
