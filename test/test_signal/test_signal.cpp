// Host unit tests of the signal timeline ring buffer (lib/MantisCore/src/mantis_signal):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_signal.h"

using mantis::signal::Track;

void setUp() {}
void tearDown() {}

void test_empty() {
    Track t;
    t.reset();
    TEST_ASSERT_EQUAL(0, t.count());
    TEST_ASSERT_EQUAL_INT8(0, t.newest());
    TEST_ASSERT_EQUAL_INT8(0, t.min());
    TEST_ASSERT_EQUAL_INT8(0, t.max());
    TEST_ASSERT_EQUAL(0, t.avg());
}

void test_push_and_order() {
    Track t;
    t.reset();
    t.push(-60);
    t.push(-50);
    t.push(-70);
    TEST_ASSERT_EQUAL(3, t.count());
    TEST_ASSERT_EQUAL_INT8(-60, t.at(0));  // oldest
    TEST_ASSERT_EQUAL_INT8(-50, t.at(1));
    TEST_ASSERT_EQUAL_INT8(-70, t.at(2));  // newest
    TEST_ASSERT_EQUAL_INT8(-70, t.newest());
}

void test_stats_ignore_gaps() {
    Track t;
    t.reset();
    t.push(-40);
    t.push(0);    // a gap (not heard)
    t.push(-60);
    t.push(-50);
    TEST_ASSERT_EQUAL(3, t.heardCount());
    TEST_ASSERT_EQUAL_INT8(-60, t.min());   // weakest heard
    TEST_ASSERT_EQUAL_INT8(-40, t.max());   // strongest heard
    TEST_ASSERT_EQUAL(-50, t.avg());        // (-40 + -60 + -50) / 3 = -50
}

void test_ring_wraps_keeping_newest() {
    Track t;
    t.reset();
    for (int i = 0; i < Track::kMax + 5; ++i) t.push(static_cast<int8_t>(-30 - i));
    TEST_ASSERT_EQUAL(Track::kMax, t.count());
    // The last sample pushed was -(30 + kMax + 4); the oldest kept is -(30 + 5).
    TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(-30 - (Track::kMax + 4)), t.newest());
    TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(-30 - 5), t.at(0));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_empty);
    RUN_TEST(test_push_and_order);
    RUN_TEST(test_stats_ignore_gaps);
    RUN_TEST(test_ring_wraps_keeping_newest);
    return UNITY_END();
}
