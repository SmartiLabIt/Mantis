// Host unit tests of the geo helpers (lib/MantisCore/src/mantis_geo):
// pio test -e native -f test_geo
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_geo.h"

using mantis::geo::distanceMeters;
using mantis::geo::withinRadius;

void setUp() {}
void tearDown() {}

void test_same_point_is_zero() {
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, static_cast<float>(distanceMeters(41.9, 12.5, 41.9, 12.5)));
}

void test_small_latitude_step() {
    // 0.001 deg of latitude is about 111.3 m anywhere.
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 111.32f,
                             static_cast<float>(distanceMeters(41.900, 12.5, 41.901, 12.5)));
}

void test_longitude_shrinks_with_latitude() {
    // 1 deg of longitude is ~111320 m at the equator, ~half that at 60 deg latitude.
    TEST_ASSERT_FLOAT_WITHIN(200.0f, 111320.0f, static_cast<float>(distanceMeters(0, 0, 0, 1)));
    TEST_ASSERT_FLOAT_WITHIN(200.0f, 55660.0f, static_cast<float>(distanceMeters(60, 0, 60, 1)));
}

void test_within_radius() {
    // A point ~111 m north of the centre.
    const double cLat = 41.960000, cLon = 12.790000;
    const double pLat = 41.961000, pLon = 12.790000;  // ~111 m away
    TEST_ASSERT_TRUE(withinRadius(pLat, pLon, cLat, cLon, 150.0));
    TEST_ASSERT_FALSE(withinRadius(pLat, pLon, cLat, cLon, 50.0));
    TEST_ASSERT_TRUE(withinRadius(cLat, cLon, cLat, cLon, 1.0));  // the centre itself
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_same_point_is_zero);
    RUN_TEST(test_small_latitude_step);
    RUN_TEST(test_longitude_shrinks_with_latitude);
    RUN_TEST(test_within_radius);
    return UNITY_END();
}
