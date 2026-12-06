// Host unit tests of the Flipper Zero name recognition (lib/MantisCore/src/mantis_flipper):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_flipper.h"

using mantis::flipper::match;

void setUp() {}
void tearDown() {}

void test_match_with_name() {
    char u[24];
    TEST_ASSERT_TRUE(match("Flipper Ub3rd00d", u, sizeof(u)));
    TEST_ASSERT_EQUAL_STRING("Ub3rd00d", u);
}

void test_match_bare_prefix() {
    char u[24];
    TEST_ASSERT_TRUE(match("Flipper", u, sizeof(u)));
    TEST_ASSERT_EQUAL_STRING("", u);
}

void test_match_underscore_separator() {
    char u[24];
    TEST_ASSERT_TRUE(match("Flipper_Zero", u, sizeof(u)));
    TEST_ASSERT_EQUAL_STRING("Zero", u);
}

void test_no_match_substring() {
    char u[24];
    TEST_ASSERT_FALSE(match("MyFlipper", u, sizeof(u)));  // not at the start
    TEST_ASSERT_EQUAL_STRING("", u);
}

void test_no_match_longer_word() {
    char u[24];
    TEST_ASSERT_FALSE(match("Flippers Bar", u, sizeof(u)));  // "Flipper" not ended by a separator
}

void test_no_match_other_name() {
    char u[24];
    TEST_ASSERT_FALSE(match("Galaxy Buds", u, sizeof(u)));
    TEST_ASSERT_FALSE(match("", u, sizeof(u)));
    TEST_ASSERT_FALSE(match(nullptr, u, sizeof(u)));
}

void test_unit_name_truncation() {
    char u[8];
    TEST_ASSERT_TRUE(match("Flipper ABCDEFGHIJ", u, sizeof(u)));
    TEST_ASSERT_EQUAL_STRING("ABCDEFG", u);  // 7 chars + null
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_match_with_name);
    RUN_TEST(test_match_bare_prefix);
    RUN_TEST(test_match_underscore_separator);
    RUN_TEST(test_no_match_substring);
    RUN_TEST(test_no_match_longer_word);
    RUN_TEST(test_no_match_other_name);
    RUN_TEST(test_unit_name_truncation);
    return UNITY_END();
}
