// Host unit tests of the LLDP/CDP parser (lib/MantisCore/src/mantis_lldp):  pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_lldp.h"

namespace lldp = mantis::lldp;

void setUp() {}
void tearDown() {}

// An LLDPDU (the bytes after the 0x88CC EtherType) with chassis MAC, port "Gi0/1", name "SW-CORE",
// a management address 192.168.1.1 and port VLAN 100.
static const uint8_t kLldpdu[] = {
    0x02, 0x07, 0x04, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF,              // chassis ID (MAC)
    0x04, 0x06, 0x05, 'G',  'i',  '0',  '/',  '1',                      // port ID (ifname)
    0x06, 0x02, 0x00, 0x78,                                            // TTL = 120
    0x0A, 0x07, 'S',  'W',  '-',  'C',  'O',  'R',  'E',                // system name
    0x10, 0x0C, 0x05, 0x01, 0xC0, 0xA8, 0x01, 0x01, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00,  // mgmt addr v4
    0xFE, 0x06, 0x00, 0x80, 0xC2, 0x01, 0x00, 0x64,                    // org 802.1 port VLAN 100
    0x00, 0x00,                                                        // end
};

void test_parse_lldp() {
    lldp::Neighbour n;
    TEST_ASSERT_TRUE(lldp::parseLldp(kLldpdu, sizeof(kLldpdu), n));
    TEST_ASSERT_TRUE(n.valid);
    TEST_ASSERT_EQUAL_STRING("LLDP", n.protocol);
    TEST_ASSERT_EQUAL_STRING("AA:BB:CC:DD:EE:FF", n.chassis);
    TEST_ASSERT_EQUAL_STRING("Gi0/1", n.port);
    TEST_ASSERT_EQUAL_STRING("SW-CORE", n.name);
    TEST_ASSERT_EQUAL_UINT16(100, n.vlan);
    TEST_ASSERT_EQUAL_UINT8(192, n.mgmtIp[0]);
    TEST_ASSERT_EQUAL_UINT8(168, n.mgmtIp[1]);
    TEST_ASSERT_EQUAL_UINT8(1, n.mgmtIp[2]);
    TEST_ASSERT_EQUAL_UINT8(1, n.mgmtIp[3]);
}

void test_parse_lldp_truncated_is_safe() {
    lldp::Neighbour n;
    // A TLV claiming more length than present must not read past the end.
    const uint8_t bad[] = {0x02, 0x40, 0x04, 0xAA};  // chassis claims 64 bytes, only 1 present
    TEST_ASSERT_FALSE(lldp::parseLldp(bad, sizeof(bad), n));
}

// A full CDP frame from the Ethernet destination.
static const uint8_t kCdp[] = {
    0x01, 0x00, 0x0C, 0xCC, 0xCC, 0xCC,  // dst (CDP multicast)
    0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF,  // src
    0x00, 0x50,                          // length
    0xAA, 0xAA, 0x03, 0x00, 0x00, 0x0C, 0x20, 0x00,  // LLC/SNAP
    0x01, 0xB4, 0x00, 0x00,              // CDP: version, ttl, checksum
    0x00, 0x01, 0x00, 0x0B, 'S', 'W', '-', 'C', 'O', 'R', 'E',           // Device ID
    0x00, 0x03, 0x00, 0x09, 'G', 'i', '0', '/', '1',                      // Port ID
    0x00, 0x06, 0x00, 0x0C, 'c', 'i', 's', 'c', 'o', ' ', 'W', 'S',       // Platform
};

void test_parse_cdp() {
    lldp::Neighbour n;
    TEST_ASSERT_TRUE(lldp::isCdpDest(kCdp));
    TEST_ASSERT_TRUE(lldp::parseCdp(kCdp, sizeof(kCdp), n));
    TEST_ASSERT_EQUAL_STRING("CDP", n.protocol);
    TEST_ASSERT_EQUAL_STRING("SW-CORE", n.chassis);
    TEST_ASSERT_EQUAL_STRING("Gi0/1", n.port);
    TEST_ASSERT_EQUAL_STRING("cisco WS", n.platform);
    TEST_ASSERT_EQUAL_STRING("SW-CORE", n.name);
}

void test_dest_recognition() {
    const uint8_t lldpMac[6] = {0x01, 0x80, 0xC2, 0x00, 0x00, 0x0E};
    const uint8_t other[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    TEST_ASSERT_TRUE(lldp::isLldpDest(lldpMac));
    TEST_ASSERT_FALSE(lldp::isLldpDest(other));
    TEST_ASSERT_FALSE(lldp::isCdpDest(lldpMac));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_parse_lldp);
    RUN_TEST(test_parse_lldp_truncated_is_safe);
    RUN_TEST(test_parse_cdp);
    RUN_TEST(test_dest_recognition);
    return UNITY_END();
}
