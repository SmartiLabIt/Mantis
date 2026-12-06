// Host unit tests of the hidden-SSID reveal (lib/MantisCore/src/mantis_hidden): pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_hidden.h"

using mantis::hidden::MgmtInfo;
using mantis::hidden::Networks;
using mantis::hidden::parse;

namespace {

const uint8_t kBssid[6] = {0x04, 0x95, 0xE6, 0xE4, 0x2B, 0xF0};

// Build a management frame of `subtype` with the given BSSID (addr3) and SSID element.
uint16_t makeMgmt(uint8_t* f, uint8_t subtype, const uint8_t* bssid, const char* ssid) {
    memset(f, 0, 96);
    f[0] = static_cast<uint8_t>(subtype << 4);  // type management (00), subtype
    memset(f + 4, 0xFF, 6);                      // addr1
    memcpy(f + 16, bssid, 6);                    // addr3 = BSSID
    const int off = subtype == 0 ? 28 : subtype == 2 ? 34 : 36;
    f[off] = 0;  // SSID element id
    const uint8_t sl = ssid != nullptr ? static_cast<uint8_t>(strlen(ssid)) : 0;
    f[off + 1] = sl;
    if (sl) memcpy(f + off + 2, ssid, sl);
    return static_cast<uint16_t>(off + 2 + sl);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_parse_probe_response() {
    uint8_t f[96];
    const uint16_t n = makeMgmt(f, 5, kBssid, "SecretNet");
    const MgmtInfo m = parse(f, n);
    TEST_ASSERT_TRUE(m.valid);
    TEST_ASSERT_EQUAL(5, m.subtype);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(kBssid, m.bssid, 6);
    TEST_ASSERT_EQUAL_STRING("SecretNet", m.ssid);
}

void test_parse_assoc_request_offset() {
    uint8_t f[96];
    const uint16_t n = makeMgmt(f, 0, kBssid, "JoinMe");
    const MgmtInfo m = parse(f, n);
    TEST_ASSERT_TRUE(m.valid);
    TEST_ASSERT_EQUAL(0, m.subtype);
    TEST_ASSERT_EQUAL_STRING("JoinMe", m.ssid);
}

void test_parse_reassoc_request_offset() {
    uint8_t f[96];
    const uint16_t n = makeMgmt(f, 2, kBssid, "BackAgain");
    const MgmtInfo m = parse(f, n);
    TEST_ASSERT_TRUE(m.valid);
    TEST_ASSERT_EQUAL_STRING("BackAgain", m.ssid);
}

void test_parse_hidden_beacon_has_empty_ssid() {
    uint8_t f[96];
    const uint16_t n = makeMgmt(f, 8, kBssid, "");  // hidden: empty SSID
    const MgmtInfo m = parse(f, n);
    TEST_ASSERT_TRUE(m.valid);
    TEST_ASSERT_EQUAL(8, m.subtype);
    TEST_ASSERT_EQUAL_STRING("", m.ssid);
}

void test_parse_ignores_other_subtypes() {
    uint8_t f[96];
    const uint16_t n = makeMgmt(f, 4, kBssid, "Probe");  // probe request: not used here
    const MgmtInfo m = parse(f, n);
    TEST_ASSERT_FALSE(m.valid);
}

void test_store_reveals_hidden() {
    Networks net;
    net.reset();
    net.seeHidden(kBssid, 1);
    TEST_ASSERT_EQUAL(1, net.count());
    TEST_ASSERT_EQUAL(0, net.revealedCount());
    TEST_ASSERT_FALSE(net.at(0).revealed);

    const int idx = net.reveal(kBssid, "SecretNet");
    TEST_ASSERT_EQUAL(0, idx);
    TEST_ASSERT_EQUAL(1, net.revealedCount());
    TEST_ASSERT_TRUE(net.at(0).revealed);
    TEST_ASSERT_EQUAL_STRING("SecretNet", net.at(0).ssid);
    TEST_ASSERT_EQUAL_UINT8(1, net.at(0).channel);
}

void test_store_ignores_reveal_of_unknown_ap() {
    Networks net;
    net.reset();
    const uint8_t other[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
    TEST_ASSERT_EQUAL(-1, net.reveal(other, "Whatever"));  // not a known hidden AP
    TEST_ASSERT_EQUAL(0, net.count());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_parse_probe_response);
    RUN_TEST(test_parse_assoc_request_offset);
    RUN_TEST(test_parse_reassoc_request_offset);
    RUN_TEST(test_parse_hidden_beacon_has_empty_ssid);
    RUN_TEST(test_parse_ignores_other_subtypes);
    RUN_TEST(test_store_reveals_hidden);
    RUN_TEST(test_store_ignores_reveal_of_unknown_ap);
    return UNITY_END();
}
