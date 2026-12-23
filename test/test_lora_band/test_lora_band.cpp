// Host unit tests of the LoRa Waterfall's arithmetic (lib/MantisCore/src/mantis_lora_band):
// pio test -e native -f test_lora_band
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_lora_band.h"

using namespace mantis::loraband;

void setUp() {}
void tearDown() {}

void test_spans_and_grids() {
    const Span eu = planSpan(0);
    TEST_ASSERT_EQUAL_UINT32(863000000u, eu.startHz);
    TEST_ASSERT_EQUAL_UINT32(870000000u, eu.endHz);
    Grid g = gridFor(eu);
    TEST_ASSERT_EQUAL_INT(kBins, g.n);
    TEST_ASSERT_EQUAL_UINT32(62500u, g.stepHz);  // 7 MHz in 112 bins
    TEST_ASSERT_EQUAL_UINT32(863031250u, g.firstHz);
    TEST_ASSERT_EQUAL_HEX8(0x03, g.bwCode);      // 62.5 kHz
    TEST_ASSERT_EQUAL_UINT32(869968750u, binHz(g, kBins - 1));

    g = gridFor(planSpan(1));  // US 915: 26 MHz, 232 kHz steps -> 250 kHz
    TEST_ASSERT_EQUAL_HEX8(0x05, g.bwCode);
    TEST_ASSERT_EQUAL_UINT32(250000u, g.bwHz);

    g = gridFor(planSpan(2));  // EU 433: 1.74 MHz, 15.5 kHz steps -> the floor of 31.25 kHz
    TEST_ASSERT_EQUAL_HEX8(0x02, g.bwCode);
    TEST_ASSERT_EQUAL_UINT32(31250u, g.bwHz);
}

void test_bin_at() {
    const Grid g = gridFor(planSpan(0));
    TEST_ASSERT_EQUAL_INT(0, binAt(g, 863000000u));
    TEST_ASSERT_EQUAL_INT(0, binAt(g, 863062499u));
    TEST_ASSERT_EQUAL_INT(1, binAt(g, 863062500u));
    TEST_ASSERT_EQUAL_INT(88, binAt(g, 868525000u));  // 5.525 MHz in, 62.5 kHz bins
    TEST_ASSERT_EQUAL_INT(-1, binAt(g, 862999999u));
    TEST_ASSERT_EQUAL_INT(-1, binAt(g, 870000000u));
}

void test_zoom() {
    const Span full = planSpan(0);
    Span z = zoomIn(full, full, 868300000u);
    TEST_ASSERT_EQUAL_UINT32(1750000u, z.width());
    TEST_ASSERT_EQUAL_UINT32(868300000u, z.center());
    z = zoomIn(full, full, 863100000u);  // near the edge: kept inside the span
    TEST_ASSERT_EQUAL_UINT32(863000000u, z.startHz);
    TEST_ASSERT_EQUAL_UINT32(1750000u, z.width());
    z = zoomIn(full, full, 869900000u);
    TEST_ASSERT_EQUAL_UINT32(870000000u, z.endHz);
    const Span z2 = zoomIn(z, full, 869500000u);  // 437.5 kHz: the last step
    TEST_ASSERT_EQUAL_UINT32(437500u, z2.width());
    TEST_ASSERT_FALSE(canZoomIn(z2));
    const Span z3 = zoomIn(z2, full, 869500000u);
    TEST_ASSERT_EQUAL_UINT32(z2.startHz, z3.startHz);  // no further
    const Grid g = gridFor(z2);
    TEST_ASSERT_EQUAL_HEX8(0x02, g.bwCode);  // 3.9 kHz steps, the receiver at 31.25 kHz
}

void test_floor_peaks_heat() {
    int8_t row[20];
    for (int i = 0; i < 20; ++i) row[i] = -120;
    row[3] = -100;
    row[4] = -90;
    row[5] = -104;   // one signal over bins 3-5, strongest at 4
    row[12] = -70;   // a stronger, narrow one
    row[18] = kNone; // no reading
    TEST_ASSERT_EQUAL_INT(-120, floorOf(row, 20));
    Peak p[4];
    int n = peaks(row, 20, -110, p, 4);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_INT(12, p[0].bin);
    TEST_ASSERT_EQUAL_INT8(-70, p[0].dbm);
    TEST_ASSERT_EQUAL_INT(1, p[0].width);
    TEST_ASSERT_EQUAL_INT(4, p[1].bin);
    TEST_ASSERT_EQUAL_INT(3, p[1].width);
    n = peaks(row, 20, -110, p, 1);  // only the strongest kept
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_INT(12, p[0].bin);

    const int8_t none[3] = {kNone, kNone, kNone};
    TEST_ASSERT_EQUAL_INT(kNone, floorOf(none, 3));
    TEST_ASSERT_EQUAL_INT(0, peaks(none, 3, -110, p, 4));

    TEST_ASSERT_EQUAL_INT(0, heat(-118, -120));    // within 3 dB of the floor
    TEST_ASSERT_EQUAL_INT(10, heat(-110, -120));
    TEST_ASSERT_EQUAL_INT(kHeatMax, heat(-50, -120));
    TEST_ASSERT_EQUAL_INT(0, heat(kNone, -120));
    TEST_ASSERT_EQUAL_UINT32(62500u, bwHzOf(0x03));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_spans_and_grids);
    RUN_TEST(test_bin_at);
    RUN_TEST(test_zoom);
    RUN_TEST(test_floor_peaks_heat);
    return UNITY_END();
}
