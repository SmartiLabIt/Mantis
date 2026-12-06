// Host unit tests of the BLE spam classification and level (lib/MantisCore/src/mantis_blespam):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_blespam.h"

using mantis::blespam::classify;
using mantis::blespam::Kind;
using mantis::blespam::Level;
using mantis::blespam::level;
using mantis::blespam::levelName;
using mantis::blespam::severity;

void setUp() {}
void tearDown() {}

void test_classify_companies() {
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::Apple), static_cast<int>(classify(0x004C, nullptr, 0)));
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::Microsoft), static_cast<int>(classify(0x0006, nullptr, 0)));
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::Samsung), static_cast<int>(classify(0x0075, nullptr, 0)));
}

void test_classify_google_fast_pair_service() {
    const uint16_t svc[2] = {0x180F, 0xFE2C};
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::Google), static_cast<int>(classify(0xFFFF, svc, 2)));
    const uint16_t eddy[1] = {0xFEAA};
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::Google), static_cast<int>(classify(0xFFFF, eddy, 1)));
}

void test_classify_none() {
    const uint16_t svc[1] = {0x180A};
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::None), static_cast<int>(classify(0x1234, svc, 1)));
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::None), static_cast<int>(classify(0xFFFF, nullptr, 0)));
}

void test_levels() {
    TEST_ASSERT_EQUAL(static_cast<int>(Level::None), static_cast<int>(level(0)));
    TEST_ASSERT_EQUAL(static_cast<int>(Level::None), static_cast<int>(level(7)));
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Possible), static_cast<int>(level(8)));
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Possible), static_cast<int>(level(15)));
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Flood), static_cast<int>(level(16)));
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Flood), static_cast<int>(level(40)));
}

void test_severity_and_names() {
    TEST_ASSERT_EQUAL(2, severity(Level::Flood));
    TEST_ASSERT_EQUAL(1, severity(Level::Possible));
    TEST_ASSERT_EQUAL(0, severity(Level::None));
    TEST_ASSERT_EQUAL_STRING("Flood", levelName(Level::Flood));
    TEST_ASSERT_EQUAL_STRING("Apple pop-up", mantis::blespam::kindName(Kind::Apple));
    TEST_ASSERT_EQUAL_STRING("Google Fast Pair", mantis::blespam::kindName(Kind::Google));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_classify_companies);
    RUN_TEST(test_classify_google_fast_pair_service);
    RUN_TEST(test_classify_none);
    RUN_TEST(test_levels);
    RUN_TEST(test_severity_and_names);
    return UNITY_END();
}
