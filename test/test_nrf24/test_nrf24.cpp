// Host unit tests of the 2.4 GHz activity spectrum (lib/MantisCore/src/mantis_nrf24):
// pio test -e native -f test_nrf24
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_nrf24.h"

using mantis::nrf24::Spectrum;

void setUp() {}
void tearDown() {}

void test_empty() {
    Spectrum s;
    s.reset();
    TEST_ASSERT_EQUAL_UINT8(0, s.level(0));
    TEST_ASSERT_EQUAL_INT(-1, s.peakChannel());
    TEST_ASSERT_EQUAL_INT(0, s.activeCount());
}

void test_hit_raises_and_saturates() {
    Spectrum s;
    s.reset();
    s.sample(40, true);
    TEST_ASSERT_EQUAL_UINT8(40, s.level(40));
    s.sample(40, true);
    TEST_ASSERT_EQUAL_UINT8(80, s.level(40));
    for (int i = 0; i < 20; ++i) s.sample(40, true);  // pile on past the ceiling
    TEST_ASSERT_EQUAL_UINT8(Spectrum::kLevelMax, s.level(40));
}

void test_miss_and_out_of_range_ignored() {
    Spectrum s;
    s.reset();
    s.sample(10, false);           // a miss does nothing
    TEST_ASSERT_EQUAL_UINT8(0, s.level(10));
    s.sample(-1, true);            // out of range: ignored, no crash
    s.sample(126, true);
    TEST_ASSERT_EQUAL_UINT8(0, s.level(-1));
    TEST_ASSERT_EQUAL_UINT8(0, s.level(200));
}

void test_decay_fades_to_zero() {
    Spectrum s;
    s.reset();
    s.sample(5, true);             // level 40
    s.decay();                     // 40 - 10 = 30
    TEST_ASSERT_EQUAL_UINT8(30, s.level(5));
    // Keep decaying with no new hits: it must reach exactly zero, not stick at a residue.
    for (int i = 0; i < 100; ++i) s.decay();
    TEST_ASSERT_EQUAL_UINT8(0, s.level(5));
}

void test_peak_and_active_count() {
    Spectrum s;
    s.reset();
    s.sample(12, true);            // Wi-Fi ch 1 area
    s.sample(62, true);
    s.sample(62, true);            // channel 62 is the busiest
    s.sample(80, true);
    TEST_ASSERT_EQUAL_INT(62, s.peakChannel());
    TEST_ASSERT_EQUAL_INT(3, s.activeCount());        // three channels have activity
    TEST_ASSERT_EQUAL_INT(1, s.activeCount(80));      // only channel 62 is at or above 80
}

void test_wifi_channel_mapping() {
    TEST_ASSERT_EQUAL_INT(1, Spectrum::wifiChannel(12));    // 2412 MHz
    TEST_ASSERT_EQUAL_INT(6, Spectrum::wifiChannel(37));    // 2437 MHz
    TEST_ASSERT_EQUAL_INT(11, Spectrum::wifiChannel(62));   // 2462 MHz
    TEST_ASSERT_EQUAL_INT(13, Spectrum::wifiChannel(72));   // 2472 MHz
    TEST_ASSERT_EQUAL_INT(14, Spectrum::wifiChannel(84));   // 2484 MHz
    TEST_ASSERT_EQUAL_INT(0, Spectrum::wifiChannel(0));     // 2400 MHz: below the band
    TEST_ASSERT_EQUAL_INT(0, Spectrum::wifiChannel(100));   // 2500 MHz: above the band
}

void test_load_levels_replaces_all() {
    Spectrum s;
    s.reset();
    s.sample(5, true);                       // some prior activity that must be overwritten
    uint8_t levels[mantis::nrf24::kChannels];
    for (int i = 0; i < mantis::nrf24::kChannels; ++i) levels[i] = 0;
    levels[62] = 200;
    levels[37] = 100;
    s.loadLevels(levels);                    // ingest a whole snapshot (as from the C5 over the link)
    TEST_ASSERT_EQUAL_UINT8(0, s.level(5));   // the prior hit is gone
    TEST_ASSERT_EQUAL_UINT8(200, s.level(62));
    TEST_ASSERT_EQUAL_UINT8(100, s.level(37));
    TEST_ASSERT_EQUAL_INT(62, s.peakChannel());
    TEST_ASSERT_EQUAL_INT(2, s.activeCount(1));
}

void test_jammer_suspected() {
    Spectrum s;
    s.reset();
    uint8_t levels[mantis::nrf24::kChannels];
    // A few busy channels (ordinary Wi-Fi/BLE): must NOT look like a jammer.
    for (int i = 0; i < mantis::nrf24::kChannels; ++i) levels[i] = 0;
    for (int i = 10; i < 25; ++i) levels[i] = 200;  // ~15 channels active
    s.loadLevels(levels);
    TEST_ASSERT_FALSE(s.jammerSuspected());
    // Broadband: most of the band saturated at once -> a jammer.
    for (int i = 0; i < mantis::nrf24::kChannels; ++i) levels[i] = 220;
    s.loadLevels(levels);
    TEST_ASSERT_TRUE(s.jammerSuspected());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_empty);
    RUN_TEST(test_hit_raises_and_saturates);
    RUN_TEST(test_miss_and_out_of_range_ignored);
    RUN_TEST(test_decay_fades_to_zero);
    RUN_TEST(test_peak_and_active_count);
    RUN_TEST(test_wifi_channel_mapping);
    RUN_TEST(test_load_levels_replaces_all);
    RUN_TEST(test_jammer_suspected);
    return UNITY_END();
}
