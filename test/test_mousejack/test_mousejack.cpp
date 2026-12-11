// Host unit tests of the Mousejack detection logic (lib/MantisCore/src/mantis_mousejack):
// pio test -e native -f test_mousejack
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_mousejack.h"

using mantis::mousejack::crc16;
using mantis::mousejack::crc16Bits;
using mantis::mousejack::Device;
using mantis::mousejack::Registry;

void setUp() {}
void tearDown() {}

void test_crc_known_vector() {
    // CRC-16/CCITT-FALSE of "123456789" is 0x29B1 (the standard check value).
    const uint8_t data[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    TEST_ASSERT_EQUAL_HEX16(0x29B1, crc16(data, sizeof(data)));
    // The bit-wise form over whole bytes matches the byte form.
    TEST_ASSERT_EQUAL_HEX16(0x29B1, crc16Bits(data, sizeof(data) * 8));
}

void test_crc_bit_length() {
    // Stopping one bit early changes the result (the CRC really is bit-granular).
    const uint8_t data[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    TEST_ASSERT_NOT_EQUAL(0x29B1, crc16Bits(data, sizeof(data) * 8 - 1));
}

void test_registry_add_and_dedupe() {
    Registry r;
    r.reset();
    const uint8_t a[5] = {0xDE, 0xAD, 0xBE, 0xEF, 0x01};
    TEST_ASSERT_EQUAL_INT(0, r.record(a, 25, 10));
    TEST_ASSERT_EQUAL_INT(1, r.count());
    // Same address again: same slot, packet count rises, channel and maxLen update.
    TEST_ASSERT_EQUAL_INT(0, r.record(a, 40, 22));
    TEST_ASSERT_EQUAL_INT(1, r.count());
    TEST_ASSERT_EQUAL_UINT16(2, r.at(0).packets);
    TEST_ASSERT_EQUAL_UINT8(40, r.at(0).channel);
    TEST_ASSERT_EQUAL_UINT8(22, r.at(0).maxLen);
    // maxLen does not shrink on a smaller packet.
    r.record(a, 40, 8);
    TEST_ASSERT_EQUAL_UINT8(22, r.at(0).maxLen);
}

void test_registry_distinct_addresses() {
    Registry r;
    r.reset();
    const uint8_t a[5] = {1, 2, 3, 4, 5};
    const uint8_t b[5] = {1, 2, 3, 4, 6};
    TEST_ASSERT_EQUAL_INT(0, r.record(a, 10, 10));
    TEST_ASSERT_EQUAL_INT(1, r.record(b, 10, 10));
    TEST_ASSERT_EQUAL_INT(2, r.count());
}

void test_registry_full_and_null() {
    Registry r;
    r.reset();
    uint8_t a[5] = {0, 0, 0, 0, 0};
    for (int i = 0; i < Registry::kMax; ++i) {
        a[4] = static_cast<uint8_t>(i);
        TEST_ASSERT_EQUAL_INT(i, r.record(a, 10, 10));
    }
    TEST_ASSERT_EQUAL_INT(Registry::kMax, r.count());
    // A new address when full is rejected...
    a[4] = 0xFF;
    TEST_ASSERT_EQUAL_INT(-1, r.record(a, 10, 10));
    // ...but an address already in the table still updates.
    a[4] = 0;
    TEST_ASSERT_EQUAL_INT(0, r.record(a, 11, 10));
    TEST_ASSERT_EQUAL_INT(-1, r.record(nullptr, 10, 10));
}

void test_registry_load_replaces_table() {
    Registry r;
    r.reset();
    uint8_t a[5] = {1, 2, 3, 4, 5};
    r.record(a, 10, 8);                       // prior content that load() must replace

    Device devs[3] = {};
    devs[0] = Device{{0xAA, 0xBB, 0xCC, 0xDD, 0xEE}, 20, 7, 12};
    devs[1] = Device{{0x11, 0x22, 0x33, 0x44, 0x55}, 37, 3, 5};
    devs[2] = Device{{0x66, 0x77, 0x88, 0x99, 0x00}, 62, 1, 22};
    r.load(devs, 3);                          // ingest a snapshot (as from the C5 over the link)

    TEST_ASSERT_EQUAL_INT(3, r.count());
    TEST_ASSERT_EQUAL_UINT8(0xAA, r.at(0).address[0]);
    TEST_ASSERT_EQUAL_UINT8(20, r.at(0).channel);
    TEST_ASSERT_EQUAL_UINT16(7, r.at(0).packets);
    TEST_ASSERT_EQUAL_UINT8(22, r.at(2).maxLen);

    // Loading more than kMax clamps to kMax; loading zero empties the table.
    Device many[Registry::kMax + 4] = {};
    r.load(many, Registry::kMax + 4);
    TEST_ASSERT_EQUAL_INT(Registry::kMax, r.count());
    r.load(devs, 0);
    TEST_ASSERT_EQUAL_INT(0, r.count());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_crc_known_vector);
    RUN_TEST(test_crc_bit_length);
    RUN_TEST(test_registry_add_and_dedupe);
    RUN_TEST(test_registry_distinct_addresses);
    RUN_TEST(test_registry_full_and_null);
    RUN_TEST(test_registry_load_replaces_table);
    return UNITY_END();
}
