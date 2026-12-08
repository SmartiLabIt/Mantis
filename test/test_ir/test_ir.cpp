// Host unit tests of the infrared NEC decode/encode (lib/MantisCore/src/mantis_ir):
// pio test -e native -f test_ir
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_ir.h"

using mantis::ir::Decoded;
using mantis::ir::decodeNec;
using mantis::ir::encodeNec;
using mantis::ir::encodeNecRepeat;
using mantis::ir::Protocol;

void setUp() {}
void tearDown() {}

// Build an NEC burst (lead + 32 bits LSB-first + stop) from a raw 32-bit word, for crafted cases.
static int buildNec(uint32_t word, uint16_t* buf) {
    int k = 0;
    buf[k++] = 9000;
    buf[k++] = 4500;
    for (int i = 0; i < 32; ++i) {
        buf[k++] = 560;
        buf[k++] = (word & (1u << i)) ? 1690 : 560;
    }
    buf[k++] = 560;
    return k;
}

void test_encode_shape() {
    uint16_t buf[80];
    const int n = encodeNec(0x04, 0x08, buf, 80);
    TEST_ASSERT_EQUAL_INT(67, n);
    TEST_ASSERT_EQUAL_UINT16(9000, buf[0]);
    TEST_ASSERT_EQUAL_UINT16(4500, buf[1]);
    TEST_ASSERT_EQUAL_UINT16(560, buf[66]);   // stop mark
    TEST_ASSERT_EQUAL_INT(-1, encodeNec(0, 0, buf, 10));  // does not fit
}

void test_round_trip() {
    const uint8_t addrs[] = {0x04, 0x00, 0xFF, 0xA5};
    const uint8_t cmds[] = {0x08, 0xFF, 0x00, 0x5A};
    uint16_t buf[80];
    for (int i = 0; i < 4; ++i) {
        const int n = encodeNec(addrs[i], cmds[i], buf, 80);
        Decoded d;
        TEST_ASSERT_TRUE(decodeNec(buf, n, d));
        TEST_ASSERT_EQUAL_INT((int)Protocol::Nec, (int)d.protocol);
        TEST_ASSERT_EQUAL_UINT16(addrs[i], d.address);
        TEST_ASSERT_EQUAL_UINT8(cmds[i], d.command);
        TEST_ASSERT_FALSE(d.extended);
    }
}

void test_repeat() {
    uint16_t buf[8];
    const int n = encodeNecRepeat(buf, 8);
    TEST_ASSERT_EQUAL_INT(3, n);
    Decoded d;
    TEST_ASSERT_TRUE(decodeNec(buf, n, d));
    TEST_ASSERT_EQUAL_INT((int)Protocol::NecRepeat, (int)d.protocol);
}

void test_extended_address() {
    // b0=0x12, b1=0x34 (not the inverse of b0), command 0x08 (b3=0xF7 = ~0x08).
    const uint32_t word = 0x12u | (0x34u << 8) | (0x08u << 16) | (0xF7u << 24);
    uint16_t buf[80];
    const int n = buildNec(word, buf);
    Decoded d;
    TEST_ASSERT_TRUE(decodeNec(buf, n, d));
    TEST_ASSERT_TRUE(d.extended);
    TEST_ASSERT_EQUAL_UINT16(0x3412, d.address);
    TEST_ASSERT_EQUAL_UINT8(0x08, d.command);
}

void test_bad_command_inverse_rejected() {
    // command 0x08 but b3 = 0x00 (not ~0x08): not a valid NEC frame.
    const uint32_t word = 0x04u | (0xFBu << 8) | (0x08u << 16) | (0x00u << 24);
    uint16_t buf[80];
    const int n = buildNec(word, buf);
    Decoded d;
    TEST_ASSERT_FALSE(decodeNec(buf, n, d));
}

void test_tolerance_and_garbage() {
    // Within tolerance (a bit off) still decodes.
    uint16_t buf[80];
    encodeNec(0x20, 0x10, buf, 80);
    buf[0] = 8700; buf[1] = 4600; buf[2] = 600; buf[3] = 500;  // perturb the lead and first bit
    Decoded d;
    TEST_ASSERT_TRUE(decodeNec(buf, 67, d));
    TEST_ASSERT_EQUAL_UINT16(0x20, d.address);
    // Garbage / too short / wrong lead is rejected.
    uint16_t junk[10] = {1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000};
    TEST_ASSERT_FALSE(decodeNec(junk, 10, d));
    TEST_ASSERT_FALSE(decodeNec(buf, 2, d));
    TEST_ASSERT_FALSE(decodeNec(nullptr, 67, d));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_encode_shape);
    RUN_TEST(test_round_trip);
    RUN_TEST(test_repeat);
    RUN_TEST(test_extended_address);
    RUN_TEST(test_bad_command_inverse_rejected);
    RUN_TEST(test_tolerance_and_garbage);
    return UNITY_END();
}
