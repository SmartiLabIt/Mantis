// Host unit tests of the ARP man-in-the-middle detection (lib/MantisCore/src/mantis_arpwatch):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_arpwatch.h"

namespace aw = mantis::arpwatch;

static const uint8_t ip1[4] = {192, 168, 1, 1};
static const uint8_t ip2[4] = {192, 168, 1, 50};
static const uint8_t ip3[4] = {192, 168, 1, 90};
static const uint8_t macA[6] = {0xC8, 0x54, 0x4B, 0x01, 0x02, 0x03};
static const uint8_t macB[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};  // the attacker

void setUp() {}
void tearDown() {}

void test_known_ip_new_mac_alerts() {
    aw::Watch w;
    TEST_ASSERT_EQUAL(aw::Alert::None, w.feed(ip1, macA));
    TEST_ASSERT_EQUAL(aw::Alert::None, w.feed(ip1, macA));            // same, no alert
    TEST_ASSERT_EQUAL(aw::Alert::MacChanged, w.feed(ip1, macB));      // gateway IP now at attacker MAC
    TEST_ASSERT_EQUAL(1, w.bindingCount());
}

void test_one_mac_many_ips_alerts() {
    aw::Watch w;
    // The attacker (macB) answers for three different IPs: poisoning the segment.
    TEST_ASSERT_EQUAL(aw::Alert::None, w.feed(ip1, macB));
    TEST_ASSERT_EQUAL(aw::Alert::None, w.feed(ip2, macB));
    TEST_ASSERT_EQUAL(aw::Alert::MultiClaim, w.feed(ip3, macB));
    TEST_ASSERT_EQUAL(3, w.ipsForMac(macB));
}

void test_ignores_zero_and_broadcast() {
    aw::Watch w;
    const uint8_t zero[6] = {0, 0, 0, 0, 0, 0};
    const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const uint8_t zeroIp[4] = {0, 0, 0, 0};
    TEST_ASSERT_EQUAL(aw::Alert::None, w.feed(ip1, zero));
    TEST_ASSERT_EQUAL(aw::Alert::None, w.feed(ip1, bcast));
    TEST_ASSERT_EQUAL(aw::Alert::None, w.feed(zeroIp, macA));
    TEST_ASSERT_EQUAL(0, w.bindingCount());
}

void test_reset_clears() {
    aw::Watch w;
    w.feed(ip1, macA);
    w.feed(ip2, macB);
    TEST_ASSERT_EQUAL(2, w.bindingCount());
    w.reset();
    TEST_ASSERT_EQUAL(0, w.bindingCount());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_known_ip_new_mac_alerts);
    RUN_TEST(test_one_mac_many_ips_alerts);
    RUN_TEST(test_ignores_zero_and_broadcast);
    RUN_TEST(test_reset_clears);
    return UNITY_END();
}
