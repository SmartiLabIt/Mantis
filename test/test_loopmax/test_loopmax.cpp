// Host unit tests of the LoopMaxPro recognition (lib/MantisCore/src/mantis_loopmax):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_loopmax.h"

using mantis::loopmax::Device;
using mantis::loopmax::Devices;
using mantis::loopmax::matchAp;

void setUp() {}
void tearDown() {}

void test_match_ap() {
    char s[16];
    TEST_ASSERT_TRUE(matchAp("LoopMax-A6F4", s, sizeof(s)));
    TEST_ASSERT_EQUAL_STRING("A6F4", s);
}

void test_match_ap_case_insensitive_prefix() {
    char s[16];
    TEST_ASSERT_TRUE(matchAp("loopmax-66cc", s, sizeof(s)));
    TEST_ASSERT_EQUAL_STRING("66cc", s);
}

void test_no_match_without_suffix() {
    char s[16];
    TEST_ASSERT_FALSE(matchAp("LoopMax-", s, sizeof(s)));
    TEST_ASSERT_EQUAL_STRING("", s);
}

void test_no_match_other_ssid() {
    char s[16];
    TEST_ASSERT_FALSE(matchAp("WI_FI", s, sizeof(s)));
    TEST_ASSERT_FALSE(matchAp("MyLoopMax-1", s, sizeof(s)));  // prefix not at the start
    TEST_ASSERT_FALSE(matchAp("", s, sizeof(s)));
    TEST_ASSERT_FALSE(matchAp(nullptr, s, sizeof(s)));
}

void test_store_add_and_dedup() {
    Devices d;
    d.reset();
    Device ap{};
    strcpy(ap.key, "LoopMax-BCFC");
    strcpy(ap.name, "LoopMax-BCFC");
    ap.ap = true;
    ap.rssi = -55;
    ap.channel = 6;
    TEST_ASSERT_EQUAL(0, d.add(ap));
    TEST_ASSERT_EQUAL(0, d.add(ap));  // same key: merge, not a new row
    TEST_ASSERT_EQUAL(1, d.count());
}

void test_store_merge_fields() {
    Devices d;
    d.reset();
    Device lan{};
    strcpy(lan.key, "loopmax-bcfc");
    strcpy(lan.name, "Prese ufficio");
    strcpy(lan.product, "MeteoWifi");
    strcpy(lan.version, "1.2.0");
    lan.lan = true;
    lan.ip[0] = 192; lan.ip[1] = 168; lan.ip[2] = 1; lan.ip[3] = 42;
    d.add(lan);
    // A later report with only a version update must keep the rest and overwrite the version.
    Device upd{};
    strcpy(upd.key, "loopmax-bcfc");
    strcpy(upd.version, "1.3.0");
    upd.lan = true;
    d.add(upd);
    TEST_ASSERT_EQUAL(1, d.count());
    const Device& e = d.at(0);
    TEST_ASSERT_EQUAL_STRING("Prese ufficio", e.name);
    TEST_ASSERT_EQUAL_STRING("MeteoWifi", e.product);
    TEST_ASSERT_EQUAL_STRING("1.3.0", e.version);
    TEST_ASSERT_EQUAL_UINT8(192, e.ip[0]);
    TEST_ASSERT_EQUAL_UINT8(42, e.ip[3]);
    TEST_ASSERT_TRUE(e.lan);
}

void test_store_empty_key_rejected() {
    Devices d;
    d.reset();
    Device bad{};
    TEST_ASSERT_EQUAL(-1, d.add(bad));
    TEST_ASSERT_EQUAL(0, d.count());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_match_ap);
    RUN_TEST(test_match_ap_case_insensitive_prefix);
    RUN_TEST(test_no_match_without_suffix);
    RUN_TEST(test_no_match_other_ssid);
    RUN_TEST(test_store_add_and_dedup);
    RUN_TEST(test_store_merge_fields);
    RUN_TEST(test_store_empty_key_rejected);
    return UNITY_END();
}
