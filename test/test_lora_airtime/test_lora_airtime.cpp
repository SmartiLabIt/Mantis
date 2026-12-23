// Host unit tests of the LoRa time on air and duty cycle (lib/MantisCore/src/mantis_lora_airtime):
// pio test -e native -f test_lora_airtime
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_lora_airtime.h"

using namespace mantis::lora;

void setUp() {}
void tearDown() {}

void test_airtime_sf7_10_bytes() {
    // SF7 / 125 kHz / 4/5, 8-symbol preamble, explicit header, CRC: 41.216 ms (the usual calculators).
    TEST_ASSERT_EQUAL_UINT32(41216u, airtimeUs(7, 125000, 1, 8, 10, true, true, false));
}

void test_airtime_sf12_64_bytes_ldro() {
    // SF12 / 125 kHz, 64 bytes, low-data-rate optimisation on: 2793.472 ms (LoRaWAN DR0, 51-byte payload).
    TEST_ASSERT_EQUAL_UINT32(2793472u, airtimeUs(12, 125000, 1, 8, 64, true, true, true));
}

void test_airtime_sf9_16_symbol_preamble() {
    // SF9 / 125 kHz, 16-symbol preamble, 50 bytes: (16 + 4.25 + 68) symbols of 4.096 ms = 361.472 ms.
    TEST_ASSERT_EQUAL_UINT32(361472u, airtimeUs(9, 125000, 1, 16, 50, true, true, false));
}

void test_airtime_grows_with_payload_and_sf() {
    TEST_ASSERT_TRUE(airtimeUs(9, 125000, 1, 8, 100, true, true, false) > airtimeUs(9, 125000, 1, 8, 20, true, true, false));
    TEST_ASSERT_TRUE(airtimeUs(10, 125000, 1, 8, 20, true, true, false) > airtimeUs(9, 125000, 1, 8, 20, true, true, false));
    TEST_ASSERT_TRUE(airtimeUs(9, 250000, 1, 8, 20, true, true, false) < airtimeUs(9, 125000, 1, 8, 20, true, true, false));
}

void test_ldro_rule() {
    TEST_ASSERT_FALSE(ldroRequired(10, 125000));
    TEST_ASSERT_TRUE(ldroRequired(11, 125000));
    TEST_ASSERT_TRUE(ldroRequired(12, 125000));
    TEST_ASSERT_FALSE(ldroRequired(12, 500000));
}

void test_band_limits() {
    TEST_ASSERT_EQUAL_UINT16(10, dutyPermilleFor(868500000u));   // g1 1 %
    TEST_ASSERT_EQUAL_UINT16(100, dutyPermilleFor(869525000u));  // g3 10 %
    TEST_ASSERT_EQUAL_UINT16(1, dutyPermilleFor(869000000u));    // g2 0.1 %
    TEST_ASSERT_EQUAL_UINT16(100, dutyPermilleFor(433920000u));  // 433 MHz 10 %
    TEST_ASSERT_EQUAL_INT8(14, maxPowerDbmFor(868100000u));
    TEST_ASSERT_EQUAL_INT8(27, maxPowerDbmFor(869525000u));
    TEST_ASSERT_EQUAL_INT8(10, maxPowerDbmFor(433920000u));
}

void test_duty_cycle_budget_and_wait() {
    DutyCycle d(3600000u, 10);  // 1 % of an hour = 36 s
    TEST_ASSERT_EQUAL_UINT32(36000u, d.budgetMs());
    uint32_t wait = 1;
    TEST_ASSERT_TRUE(d.canSend(0, 30000, &wait));
    d.record(0, 30000);
    TEST_ASSERT_EQUAL_UINT32(30000u, d.usedMs(1000));
    TEST_ASSERT_TRUE(d.canSend(1000, 5000, &wait));
    TEST_ASSERT_FALSE(d.canSend(1000, 7000, &wait));
    // The minute that holds the 30 s leaves the window at 60 minutes.
    TEST_ASSERT_EQUAL_UINT32(3600000u - 1000u, wait);
    TEST_ASSERT_TRUE(d.canSend(3600000u, 7000, &wait));
    TEST_ASSERT_EQUAL_UINT32(0u, d.usedMs(3600000u));
}

void test_duty_cycle_never_fits() {
    DutyCycle d(3600000u, 10);
    uint32_t wait = 5;
    TEST_ASSERT_FALSE(d.canSend(0, 40000, &wait));  // longer than the whole 36 s budget
    TEST_ASSERT_EQUAL_UINT32(0u, wait);
}

void test_duty_cycle_frees_oldest_first() {
    DutyCycle d(3600000u, 10);
    d.record(0, 20000);           // minute 0
    d.record(10 * 60000, 15000);  // minute 10
    uint32_t wait = 0;
    // 35 s used; 10 s more needs minute 0 (20 s) to leave, not minute 10.
    TEST_ASSERT_FALSE(d.canSend(11 * 60000, 10000, &wait));
    TEST_ASSERT_EQUAL_UINT32(60u * 60000u - 11u * 60000u, wait);
}

void test_period_for_duty() {
    // 71 ms at 1 %: 7.1 s, + 15 % = 8.165 s.
    TEST_ASSERT_EQUAL_UINT32(8165u, periodForDutyMs(71, 10, 3000));
    // At 10 % it would be 0.8 s: the minimum wins.
    TEST_ASSERT_EQUAL_UINT32(3000u, periodForDutyMs(71, 100, 3000));
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, periodForDutyMs(71, 0, 3000));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_airtime_sf7_10_bytes);
    RUN_TEST(test_airtime_sf12_64_bytes_ldro);
    RUN_TEST(test_airtime_sf9_16_symbol_preamble);
    RUN_TEST(test_airtime_grows_with_payload_and_sf);
    RUN_TEST(test_ldro_rule);
    RUN_TEST(test_band_limits);
    RUN_TEST(test_duty_cycle_budget_and_wait);
    RUN_TEST(test_duty_cycle_never_fits);
    RUN_TEST(test_duty_cycle_frees_oldest_first);
    RUN_TEST(test_period_for_duty);
    return UNITY_END();
}
