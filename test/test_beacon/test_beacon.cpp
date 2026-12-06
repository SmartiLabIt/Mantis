// Host unit tests of the iBeacon / Eddystone decoding (lib/MantisCore/src/mantis_beacon):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_beacon.h"

using mantis::beacon::Beacon;
using mantis::beacon::decode;
using mantis::beacon::Type;

void setUp() {}
void tearDown() {}

void test_ibeacon() {
    // AD: flags (optional skipped) + manufacturer data with the Apple iBeacon prefix.
    uint8_t adv[31];
    int n = 0;
    adv[n++] = 0x1A;        // length 26
    adv[n++] = 0xFF;        // manufacturer data
    adv[n++] = 0x4C; adv[n++] = 0x00;   // company 0x004C Apple
    adv[n++] = 0x02; adv[n++] = 0x15;   // iBeacon type + length
    for (int i = 0; i < 16; ++i) adv[n++] = static_cast<uint8_t>(i + 1);  // UUID 01..10
    adv[n++] = 0x00; adv[n++] = 0x2A;   // major 42
    adv[n++] = 0x01; adv[n++] = 0x00;   // minor 256
    adv[n++] = static_cast<uint8_t>(-59);  // tx power

    const Beacon b = decode(adv, static_cast<uint8_t>(n));
    TEST_ASSERT_EQUAL(static_cast<int>(Type::IBeacon), static_cast<int>(b.type));
    TEST_ASSERT_EQUAL_UINT16(42, b.major);
    TEST_ASSERT_EQUAL_UINT16(256, b.minor);
    TEST_ASSERT_EQUAL_INT8(-59, b.txPower);
    TEST_ASSERT_EQUAL_UINT8(0x01, b.uuid[0]);
    TEST_ASSERT_EQUAL_UINT8(0x10, b.uuid[15]);
}

void test_eddystone_url() {
    // Service data for 0xFEAA, URL frame: https://www. + "example" + .com/
    uint8_t adv[31];
    int n = 1;                         // adv[0] is the AD length, filled in at the end
    const char* host = "example";
    const uint8_t hostLen = 7;
    adv[n++] = 0x16;                   // service data, 16-bit UUID
    adv[n++] = 0xAA; adv[n++] = 0xFE;  // 0xFEAA
    adv[n++] = 0x10;                   // URL frame
    adv[n++] = static_cast<uint8_t>(-20);  // tx power
    adv[n++] = 0x01;                   // scheme https://www.
    for (uint8_t i = 0; i < hostLen; ++i) adv[n++] = static_cast<uint8_t>(host[i]);
    adv[n++] = 0x00;                   // .com/
    adv[0] = static_cast<uint8_t>(n - 1);

    const Beacon b = decode(adv, static_cast<uint8_t>(n));
    TEST_ASSERT_EQUAL(static_cast<int>(Type::EddystoneURL), static_cast<int>(b.type));
    TEST_ASSERT_EQUAL_STRING("https://www.example.com/", b.url);
    TEST_ASSERT_EQUAL_INT8(-20, b.txPower);
}

void test_eddystone_uid() {
    uint8_t adv[31];
    int n = 1;                         // adv[0] is the AD length, filled in at the end
    adv[n++] = 0x16;
    adv[n++] = 0xAA; adv[n++] = 0xFE;
    adv[n++] = 0x00;                   // UID frame
    adv[n++] = static_cast<uint8_t>(-18);  // tx
    for (int i = 0; i < 10; ++i) adv[n++] = static_cast<uint8_t>(0xA0 + i);  // namespace
    for (int i = 0; i < 6; ++i) adv[n++] = static_cast<uint8_t>(0xB0 + i);   // instance
    adv[0] = static_cast<uint8_t>(n - 1);

    const Beacon b = decode(adv, static_cast<uint8_t>(n));
    TEST_ASSERT_EQUAL(static_cast<int>(Type::EddystoneUID), static_cast<int>(b.type));
    TEST_ASSERT_EQUAL_UINT8(0xA0, b.nid[0]);
    TEST_ASSERT_EQUAL_UINT8(0xB5, b.bid[5]);
}

void test_not_a_beacon() {
    // A plain advertisement with a name only.
    uint8_t adv[10];
    int n = 0;
    adv[n++] = 0x05;
    adv[n++] = 0x09;  // complete local name
    adv[n++] = 'T'; adv[n++] = 'e'; adv[n++] = 's'; adv[n++] = 't';
    const Beacon b = decode(adv, static_cast<uint8_t>(n));
    TEST_ASSERT_EQUAL(static_cast<int>(Type::None), static_cast<int>(b.type));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_ibeacon);
    RUN_TEST(test_eddystone_url);
    RUN_TEST(test_eddystone_uid);
    RUN_TEST(test_not_a_beacon);
    return UNITY_END();
}
