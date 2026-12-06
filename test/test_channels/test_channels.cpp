// Host unit tests of the 2.4 GHz channel congestion (lib/MantisCore/src/mantis_channels):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_channels.h"

using mantis::channels::bestChannel24;
using mantis::channels::kChannels24;
using mantis::channels::overlapScore24;

void setUp() {}
void tearDown() {}

void test_empty_defaults_to_channel_1() {
    uint8_t c[kChannels24] = {};
    TEST_ASSERT_EQUAL(1, bestChannel24(c));
    TEST_ASSERT_EQUAL(0, overlapScore24(6, c));
}

void test_crowded_channel_1_recommends_11() {
    uint8_t c[kChannels24] = {};
    c[0] = 5;  // five APs on channel 1
    // Score on 1 is high (5*5=25), on 6 is 5*(5-5)=0, on 11 is 0.
    TEST_ASSERT_EQUAL(25, overlapScore24(1, c));
    TEST_ASSERT_EQUAL(0, overlapScore24(6, c));
    const int best = bestChannel24(c);
    TEST_ASSERT_TRUE(best == 6 || best == 11);  // either empty channel is fine; both score 0
}

void test_overlap_counts_neighbours() {
    uint8_t c[kChannels24] = {};
    c[2] = 1;  // one AP on channel 3
    // Channel 1 is 2 away from 3: weight 3. Channel 6 is 3 away: weight 2.
    TEST_ASSERT_EQUAL(3, overlapScore24(1, c));
    TEST_ASSERT_EQUAL(2, overlapScore24(6, c));
    TEST_ASSERT_EQUAL(5, overlapScore24(3, c));
}

void test_best_avoids_the_busy_side() {
    uint8_t c[kChannels24] = {};
    c[0] = 3;  // channel 1 busy
    c[2] = 2;  // channel 3 busy
    // 1 and 6 are near the crowd; 11 is far -> best should be 11.
    TEST_ASSERT_EQUAL(11, bestChannel24(c));
}

void test_out_of_range_is_zero() {
    uint8_t c[kChannels24] = {};
    c[5] = 2;
    TEST_ASSERT_EQUAL(0, overlapScore24(0, c));
    TEST_ASSERT_EQUAL(0, overlapScore24(14, c));
    TEST_ASSERT_EQUAL(0, overlapScore24(6, nullptr));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_empty_defaults_to_channel_1);
    RUN_TEST(test_crowded_channel_1_recommends_11);
    RUN_TEST(test_overlap_counts_neighbours);
    RUN_TEST(test_best_avoids_the_busy_side);
    RUN_TEST(test_out_of_range_is_zero);
    return UNITY_END();
}
