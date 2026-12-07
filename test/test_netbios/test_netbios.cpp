// Host unit tests of the NetBIOS node-status query/parse (lib/MantisCore/src/mantis_netbios):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_netbios.h"

namespace nb = mantis::netbios;

void setUp() {}
void tearDown() {}

void test_build_query() {
    uint8_t q[nb::kQueryLen];
    TEST_ASSERT_EQUAL_UINT(nb::kQueryLen, nb::buildQuery(q, sizeof(q)));
    TEST_ASSERT_EQUAL_HEX8(0x00, q[4]);  // QDCOUNT = 1
    TEST_ASSERT_EQUAL_HEX8(0x01, q[5]);
    TEST_ASSERT_EQUAL_HEX8(0x20, q[12]);  // encoded name length
    TEST_ASSERT_EQUAL_HEX8('C', q[13]);   // "*" encodes to "CK"...
    TEST_ASSERT_EQUAL_HEX8('K', q[14]);
    TEST_ASSERT_EQUAL_HEX8(0x00, q[46]);  // type NBSTAT 0x0021
    TEST_ASSERT_EQUAL_HEX8(0x21, q[47]);
    TEST_ASSERT_EQUAL_HEX8(0x00, q[48]);  // class IN 0x0001
    TEST_ASSERT_EQUAL_HEX8(0x01, q[49]);
}

void test_build_query_small_buffer() {
    uint8_t q[nb::kQueryLen - 1];
    TEST_ASSERT_EQUAL_UINT(0, nb::buildQuery(q, sizeof(q)));
}

static void putName(uint8_t* p, const char* name, uint8_t type, uint16_t flags) {
    memset(p, ' ', 15);
    const size_t n = strlen(name);
    memcpy(p, name, n < 15 ? n : 15);
    p[15] = type;
    p[16] = (uint8_t)(flags >> 8);
    p[17] = (uint8_t)(flags & 0xFF);
}

void test_parse_name_picks_unique_workstation() {
    uint8_t r[57 + 18 * 2];
    memset(r, 0, sizeof(r));
    r[56] = 2;                                    // two names
    putName(r + 57, "WORKGROUP", 0x00, 0x8400);   // group name (skip)
    putName(r + 57 + 18, "DESKTOP-ABC", 0x00, 0x0400);  // unique workstation name (take)

    char name[20];
    TEST_ASSERT_TRUE(nb::parseName(r, sizeof(r), name, sizeof(name)));
    TEST_ASSERT_EQUAL_STRING("DESKTOP-ABC", name);
}

void test_parse_name_none() {
    uint8_t r[57 + 18];
    memset(r, 0, sizeof(r));
    r[56] = 1;
    putName(r + 57, "WORKGROUP", 0x00, 0x8400);  // only a group name
    char name[20];
    TEST_ASSERT_FALSE(nb::parseName(r, sizeof(r), name, sizeof(name)));
}

void test_parse_name_short_reply() {
    uint8_t r[40] = {0};
    char name[20];
    TEST_ASSERT_FALSE(nb::parseName(r, sizeof(r), name, sizeof(name)));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_build_query);
    RUN_TEST(test_build_query_small_buffer);
    RUN_TEST(test_parse_name_picks_unique_workstation);
    RUN_TEST(test_parse_name_none);
    RUN_TEST(test_parse_name_short_reply);
    return UNITY_END();
}
