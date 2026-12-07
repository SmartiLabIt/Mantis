// Mantis - parse the neighbour-discovery frames a switch sends: LLDP (IEEE 802.1AB) and CDP (Cisco).
//
// Pure C++, no hardware. A managed switch (and many access points, IP phones and NASes) announces
// itself on each port with an LLDP or CDP frame every ~30 s: who it is and which port you are plugged
// into. The wired "neighbour" tool captures those frames and hands the bytes here to read the switch
// name, the port, the VLAN and the management address. Host tests cover it (test/test_lldp).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::lldp {

// Destination MACs these frames use (so the capture can recognise them).
// LLDP: 01:80:C2:00:00:0E. CDP: 01:00:0C:CC:CC:CC.
constexpr uint16_t kEtherTypeLldp = 0x88CC;

struct Neighbour {
    bool valid = false;
    char protocol[6] = "";   // "LLDP" or "CDP"
    char chassis[32] = "";   // chassis ID (LLDP) / device ID (CDP)
    char port[32] = "";      // port ID / port the frame came in on
    char name[32] = "";      // system name
    char platform[48] = "";  // system description (LLDP) / platform (CDP)
    uint16_t vlan = 0;       // port VLAN ID, 0 if not given
    uint8_t mgmtIp[4] = {0, 0, 0, 0};  // management address, 0.0.0.0 if not given
};

// Parse an LLDPDU - the bytes after the 0x88CC EtherType. Fills out and returns true if it carried at
// least a chassis or port ID.
bool parseLldp(const uint8_t* lldpdu, size_t len, Neighbour& out);

// Parse a full CDP frame (from the Ethernet destination). Fills out and returns true if it is a CDP
// frame with at least a device or port ID.
bool parseCdp(const uint8_t* frame, size_t len, Neighbour& out);

// True if the Ethernet destination MAC is the LLDP or the CDP multicast address.
bool isLldpDest(const uint8_t dst[6]);
bool isCdpDest(const uint8_t dst[6]);

}  // namespace mantis::lldp
