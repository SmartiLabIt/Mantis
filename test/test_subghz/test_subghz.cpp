// Host unit tests of the sub-GHz OOK decode/encode (lib/MantisCore/src/mantis_subghz):
// pio test -e native -f test_subghz
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_subghz.h"

using mantis::subghz::ookDecode;
using mantis::subghz::ookEncode;

void setUp() {}
void tearDown() {}

void test_encode_shape() {
    uint16_t buf[80];
    const int n = ookEncode(0x5A5, 12, buf, 80);
    TEST_ASSERT_EQUAL_INT(26, n);              // 12*2 + 2
    TEST_ASSERT_EQUAL_UINT16(350, buf[0]);     // MSB of 0x5A5 is 0: short high
    TEST_ASSERT_EQUAL_UINT16(1050, buf[1]);    // then long low
    TEST_ASSERT_EQUAL_UINT16(350, buf[24]);    // sync high
    TEST_ASSERT_EQUAL_UINT16(10850, buf[25]);  // sync low = 31*350
    TEST_ASSERT_EQUAL_INT(-1, ookEncode(0, 12, buf, 10));         // does not fit
    TEST_ASSERT_EQUAL_INT(-1, ookEncode(0, 0, buf, 80));          // bits out of range
    TEST_ASSERT_EQUAL_INT(-1, ookEncode(0, 8, 3000, buf, 80));    // pulse too large (31*Te overflows)
}

void test_round_trip() {
    const uint32_t codes[] = {0x5A5, 0xABCDE, 0x123456, 0xFF};
    const int bitsArr[] = {12, 20, 24, 8};
    uint16_t buf[80];
    for (int i = 0; i < 4; ++i) {
        const int n = ookEncode(codes[i], bitsArr[i], buf, 80);
        uint32_t code = 0;
        int bits = 0;
        TEST_ASSERT_TRUE(ookDecode(buf, n, code, bits));
        TEST_ASSERT_EQUAL_INT(bitsArr[i], bits);
        TEST_ASSERT_EQUAL_HEX32(codes[i], code);
    }
}

void test_round_trip_other_base() {
    uint16_t buf[80];
    const int n = ookEncode(0x1A, 8, 500, buf, 80);  // base pulse 500 us
    uint32_t code = 0;
    int bits = 0;
    TEST_ASSERT_TRUE(ookDecode(buf, n, code, bits));  // decode auto-scales
    TEST_ASSERT_EQUAL_INT(8, bits);
    TEST_ASSERT_EQUAL_HEX32(0x1A, code);
}

void test_reject_without_sync() {
    uint16_t buf[80];
    const int n = ookEncode(0x5A5, 12, buf, 80);
    buf[n - 1] = 350;  // kill the long sync gap
    uint32_t code = 0;
    int bits = 0;
    TEST_ASSERT_FALSE(ookDecode(buf, n, code, bits));
}

void test_reject_bad_input() {
    uint16_t buf[80];
    const int n = ookEncode(0x5A5, 12, buf, 80);
    uint32_t code = 0;
    int bits = 0;
    TEST_ASSERT_FALSE(ookDecode(buf, n - 1, code, bits));  // odd length
    TEST_ASSERT_FALSE(ookDecode(buf, 4, code, bits));      // too short
    TEST_ASSERT_FALSE(ookDecode(nullptr, n, code, bits));
    // An ambiguous bit (equal high and low) is rejected.
    uint16_t amb[10] = {500, 500, 1050, 350, 350, 1050, 1050, 350, 350, 10850};
    TEST_ASSERT_FALSE(ookDecode(amb, 10, code, bits));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_encode_shape);
    RUN_TEST(test_round_trip);
    RUN_TEST(test_round_trip_other_base);
    RUN_TEST(test_reject_without_sync);
    RUN_TEST(test_reject_bad_input);
    return UNITY_END();
}
