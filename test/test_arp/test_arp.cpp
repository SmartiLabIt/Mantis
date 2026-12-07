// Host unit tests of the ARP frame builder/parser (lib/MantisCore/src/mantis_arp):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_arp.h"

namespace arp = mantis::arp;

void setUp() {}
void tearDown() {}

static const uint8_t kMacA[6] = {0x28, 0x84, 0x85, 0x42, 0x22, 0xCD};
static const uint8_t kMacB[6] = {0xAA, 0xBB, 0xCC, 0x11, 0x22, 0x33};
static const uint8_t kIpA[4] = {192, 168, 1, 80};
static const uint8_t kIpB[4] = {192, 168, 1, 1};

void test_build_request_round_trips() {
    uint8_t f[arp::kFrameLen];
    TEST_ASSERT_EQUAL_UINT(arp::kFrameLen, arp::buildRequest(f, sizeof(f), kMacA, kIpA, kIpB));

    // Ethernet: broadcast destination, our source, ARP EtherType.
    for (int i = 0; i < 6; ++i) TEST_ASSERT_EQUAL_HEX8(0xFF, f[i]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kMacA, f + 6, 6);
    TEST_ASSERT_EQUAL_HEX8(0x08, f[12]);
    TEST_ASSERT_EQUAL_HEX8(0x06, f[13]);

    arp::View v;
    TEST_ASSERT_TRUE(arp::parse(f, sizeof(f), v));
    TEST_ASSERT_EQUAL_UINT16(arp::Request, v.op);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kMacA, v.senderMac, 6);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kIpA, v.senderIp, 4);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kIpB, v.targetIp, 4);
    for (int i = 0; i < 6; ++i) TEST_ASSERT_EQUAL_HEX8(0, v.targetMac[i]);  // unknown in a request
}

void test_build_reply_round_trips() {
    uint8_t f[arp::kFrameLen];
    // Tell B that kIpA is at kMacA.
    TEST_ASSERT_EQUAL_UINT(arp::kFrameLen, arp::buildReply(f, sizeof(f), kMacB, kMacA, kIpA, kMacB, kIpB));
    arp::View v;
    TEST_ASSERT_TRUE(arp::parse(f, sizeof(f), v));
    TEST_ASSERT_EQUAL_UINT16(arp::Reply, v.op);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kMacA, v.senderMac, 6);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kIpA, v.senderIp, 4);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kMacB, v.targetMac, 6);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kIpB, v.targetIp, 4);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kMacB, f, 6);  // Ethernet destination is dstMac
}

void test_parse_rejects_non_arp() {
    uint8_t f[arp::kFrameLen];
    arp::buildRequest(f, sizeof(f), kMacA, kIpA, kIpB);
    arp::View v;

    uint8_t ip = f[12];  // flip the EtherType to IPv4 (0x0800): not ARP anymore
    f[12] = 0x08;
    f[13] = 0x00;
    TEST_ASSERT_FALSE(arp::parse(f, sizeof(f), v));
    f[12] = 0x08;
    f[13] = 0x06;
    (void)ip;
    TEST_ASSERT_TRUE(arp::parse(f, sizeof(f), v));  // restored

    f[18] = 8;  // bad HLEN
    TEST_ASSERT_FALSE(arp::parse(f, sizeof(f), v));
}

void test_parse_rejects_short_frame() {
    uint8_t f[arp::kFrameLen];
    arp::buildRequest(f, sizeof(f), kMacA, kIpA, kIpB);
    arp::View v;
    TEST_ASSERT_FALSE(arp::parse(f, arp::kFrameLen - 1, v));
    TEST_ASSERT_FALSE(arp::parse(nullptr, arp::kFrameLen, v));
}

void test_build_rejects_small_buffer() {
    uint8_t f[arp::kFrameLen];
    TEST_ASSERT_EQUAL_UINT(0, arp::buildRequest(f, arp::kFrameLen - 1, kMacA, kIpA, kIpB));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_build_request_round_trips);
    RUN_TEST(test_build_reply_round_trips);
    RUN_TEST(test_parse_rejects_non_arp);
    RUN_TEST(test_parse_rejects_short_frame);
    RUN_TEST(test_build_rejects_small_buffer);
    return UNITY_END();
}
