// Host unit tests of the tracker-shadowing level (lib/MantisCore/src/mantis_tracker):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_tracker.h"

using mantis::tracker::classify;
using mantis::tracker::isConcern;
using mantis::tracker::Level;
using mantis::tracker::levelText;
using mantis::tracker::Observation;
using mantis::tracker::severity;
using mantis::tracker::Thresholds;

namespace {
const Thresholds kT;  // defaults: linger 120 s, follow 300 s, stale 60 s, minHeard 10
}

void setUp() {}
void tearDown() {}

void test_just_seen_is_nearby() {
    Observation o;
    o.firstSeenMs = 1000;
    o.lastSeenMs = 1000;
    o.heard = 1;
    o.separated = false;
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Nearby), static_cast<int>(classify(o, 1000, kT)));
}

void test_separated_and_long_is_following() {
    Observation o;
    o.firstSeenMs = 0;
    o.lastSeenMs = 310000;  // span 310 s >= followMs
    o.heard = 200;
    o.separated = true;
    const Level l = classify(o, 311000, kT);  // heard 1 s ago: fresh
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Following), static_cast<int>(l));
    TEST_ASSERT_TRUE(isConcern(l));
    TEST_ASSERT_EQUAL(2, severity(l));
}

void test_long_but_not_separated_is_lingering() {
    Observation o;
    o.firstSeenMs = 0;
    o.lastSeenMs = 310000;
    o.heard = 200;
    o.separated = false;  // owner is with it
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Lingering), static_cast<int>(classify(o, 311000, kT)));
}

void test_separated_but_between_linger_and_follow_is_lingering() {
    Observation o;
    o.firstSeenMs = 0;
    o.lastSeenMs = 150000;  // span 150 s: >= linger, < follow
    o.heard = 100;
    o.separated = true;
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Lingering), static_cast<int>(classify(o, 151000, kT)));
}

void test_stale_is_nearby_even_if_long_and_separated() {
    Observation o;
    o.firstSeenMs = 0;
    o.lastSeenMs = 310000;
    o.heard = 200;
    o.separated = true;
    // Last heard 120 s ago (> staleMs): it is gone.
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Nearby), static_cast<int>(classify(o, 430000, kT)));
}

void test_too_few_adverts_is_nearby() {
    Observation o;
    o.firstSeenMs = 0;
    o.lastSeenMs = 310000;
    o.heard = 3;  // < minHeard: not a steady presence (e.g. one blip then nothing)
    o.separated = true;
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Nearby), static_cast<int>(classify(o, 311000, kT)));
}

void test_level_text_and_concern() {
    TEST_ASSERT_EQUAL_STRING("Following you?", levelText(Level::Following));
    TEST_ASSERT_EQUAL_STRING("Lingering nearby", levelText(Level::Lingering));
    TEST_ASSERT_EQUAL_STRING("Nearby", levelText(Level::Nearby));
    TEST_ASSERT_FALSE(isConcern(Level::Nearby));
    TEST_ASSERT_TRUE(isConcern(Level::Lingering));
    TEST_ASSERT_TRUE(isConcern(Level::Following));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_just_seen_is_nearby);
    RUN_TEST(test_separated_and_long_is_following);
    RUN_TEST(test_long_but_not_separated_is_lingering);
    RUN_TEST(test_separated_but_between_linger_and_follow_is_lingering);
    RUN_TEST(test_stale_is_nearby_even_if_long_and_separated);
    RUN_TEST(test_too_few_adverts_is_nearby);
    RUN_TEST(test_level_text_and_concern);
    return UNITY_END();
}
