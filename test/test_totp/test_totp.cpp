// Host unit tests of TOTP (lib/MantisCore/src/mantis_totp), against the RFC 6238 vectors:
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_totp.h"

namespace totp = mantis::totp;

void setUp() {}
void tearDown() {}

// RFC 6238 Appendix B uses the SHA-1 seed "12345678901234567890" (20 ASCII bytes).
static const uint8_t kSeed[20] = {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0',
                                  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0'};
// The same seed base32-encoded (what an authenticator app is given).
static const char* kSeedB32 = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ";

void test_rfc6238_vectors_8_digits() {
    TEST_ASSERT_EQUAL_UINT32(94287082u, totp::codeAt(kSeed, 20, 59u, 30, 8));
    TEST_ASSERT_EQUAL_UINT32(7081804u, totp::codeAt(kSeed, 20, 1111111109u, 30, 8));
    TEST_ASSERT_EQUAL_UINT32(14050471u, totp::codeAt(kSeed, 20, 1111111111u, 30, 8));
    TEST_ASSERT_EQUAL_UINT32(89005924u, totp::codeAt(kSeed, 20, 1234567890u, 30, 8));
    TEST_ASSERT_EQUAL_UINT32(69279037u, totp::codeAt(kSeed, 20, 2000000000u, 30, 8));
}

void test_six_digits() {
    // The 6-digit code is the 8-digit one modulo 10^6.
    TEST_ASSERT_EQUAL_UINT32(287082u, totp::codeAt(kSeed, 20, 59u, 30, 6));
}

void test_base32_decode() {
    uint8_t out[32];
    const int n = totp::base32Decode(kSeedB32, out, sizeof(out));
    TEST_ASSERT_EQUAL_INT(20, n);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kSeed, out, 20);
    // spaces and lower case are tolerated
    uint8_t out2[32];
    TEST_ASSERT_EQUAL_INT(20, totp::base32Decode("gezd gnbv gy3t qojq gezd gnbv gy3t qojq", out2, sizeof(out2)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kSeed, out2, 20);
}

void test_base32_bad_char() {
    uint8_t out[32];
    TEST_ASSERT_EQUAL_INT(-1, totp::base32Decode("GEZD!NBV", out, sizeof(out)));  // '!' and '1' invalid
}

void test_codeFor_matches() {
    // codeFor decodes the base32 then does the 6-digit code: same as the seed path.
    TEST_ASSERT_EQUAL_INT32(287082, totp::codeFor(kSeedB32, 59u));
    TEST_ASSERT_EQUAL_INT32(-1, totp::codeFor("not base 32 !!", 59u));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_rfc6238_vectors_8_digits);
    RUN_TEST(test_six_digits);
    RUN_TEST(test_base32_decode);
    RUN_TEST(test_base32_bad_char);
    RUN_TEST(test_codeFor_matches);
    return UNITY_END();
}
