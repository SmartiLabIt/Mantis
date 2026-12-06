// Host unit tests of the evil-twin detection (lib/MantisCore/src/mantis_eviltwin):
// pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>
#include <vector>

#include "mantis_eviltwin.h"

using mantis::eviltwin::analyze;
using mantis::eviltwin::Ap;
using mantis::eviltwin::Finding;
using mantis::eviltwin::Reason;

namespace {

// wifi_auth_mode_t values used in the tests.
constexpr uint8_t kOpen = 0, kWep = 1, kWpa2 = 3, kWpa3 = 6, kWpa2Wpa3 = 7;

Ap ap(const char* ssid, uint8_t last, uint8_t auth, uint8_t channel, int8_t rssi) {
    Ap a {};
    const uint8_t base[6] = {0x02, 0x00, 0x00, 0x00, 0x00, last};
    memcpy(a.bssid, base, 6);
    strncpy(a.ssid, ssid, sizeof(a.ssid) - 1);
    a.auth = auth;
    a.channel = channel;
    a.rssi = rssi;
    return a;
}

std::vector<Finding> run(const std::vector<Ap>& aps) {
    std::vector<Finding> out(16);
    const int n = analyze(aps.data(), static_cast<int>(aps.size()), out.data(), 16);
    out.resize(n);
    return out;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_unique_names_no_finding() {
    auto f = run({ap("HomeA", 1, kWpa2, 1, -50), ap("HomeB", 2, kWpa2, 6, -60)});
    TEST_ASSERT_EQUAL(0, f.size());
}

void test_open_twin_of_protected() {
    auto f = run({ap("Cafe", 1, kWpa2, 1, -60), ap("Cafe", 2, kOpen, 1, -50)});
    TEST_ASSERT_EQUAL(1, f.size());
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::OpenTwin), static_cast<int>(f[0].reason));
    TEST_ASSERT_EQUAL(2, f[0].count);
    TEST_ASSERT_EQUAL(kOpen, f[0].suspectAuth);     // the suspect is the open one
    TEST_ASSERT_EQUAL(kWpa2, f[0].genuineAuth);
}

void test_security_downgrade() {
    auto f = run({ap("Net", 1, kWpa2, 6, -55), ap("Net", 2, kWep, 6, -65)});
    TEST_ASSERT_EQUAL(1, f.size());
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::Downgrade), static_cast<int>(f[0].reason));
    TEST_ASSERT_EQUAL(kWep, f[0].suspectAuth);
}

void test_mesh_is_duplicate_name() {
    auto f = run({ap("Home", 1, kWpa2, 1, -50), ap("Home", 2, kWpa2, 6, -55), ap("Home", 3, kWpa2, 11, -70)});
    TEST_ASSERT_EQUAL(1, f.size());
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::DuplicateName), static_cast<int>(f[0].reason));
    TEST_ASSERT_EQUAL(3, f[0].count);
}

void test_wpa2_wpa3_transition_not_a_downgrade() {
    // A WPA2 and a WPA2/WPA3 BSSID of the same mesh must not look like a downgrade.
    auto f = run({ap("Trans", 1, kWpa2, 1, -50), ap("Trans", 2, kWpa2Wpa3, 6, -55)});
    TEST_ASSERT_EQUAL(1, f.size());
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::DuplicateName), static_cast<int>(f[0].reason));
}

void test_hidden_networks_ignored() {
    auto f = run({ap("", 1, kWpa2, 1, -50), ap("", 2, kOpen, 1, -40)});
    TEST_ASSERT_EQUAL(0, f.size());
}

void test_strongest_open_is_the_suspect() {
    auto f = run({ap("Shop", 1, kOpen, 1, -70), ap("Shop", 2, kOpen, 1, -45), ap("Shop", 3, kWpa2, 1, -60)});
    TEST_ASSERT_EQUAL(1, f.size());
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::OpenTwin), static_cast<int>(f[0].reason));
    TEST_ASSERT_EQUAL(-45, f[0].suspectRssi);  // the closest open copy
}

void test_severe_findings_sort_first() {
    auto f = run({ap("Mesh", 1, kWpa3, 1, -50), ap("Mesh", 2, kWpa3, 6, -55),
                  ap("Evil", 3, kWpa2, 1, -60), ap("Evil", 4, kOpen, 1, -50)});
    TEST_ASSERT_EQUAL(2, f.size());
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::OpenTwin), static_cast<int>(f[0].reason));
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::DuplicateName), static_cast<int>(f[1].reason));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_unique_names_no_finding);
    RUN_TEST(test_open_twin_of_protected);
    RUN_TEST(test_security_downgrade);
    RUN_TEST(test_mesh_is_duplicate_name);
    RUN_TEST(test_wpa2_wpa3_transition_not_a_downgrade);
    RUN_TEST(test_hidden_networks_ignored);
    RUN_TEST(test_strongest_open_is_the_suspect);
    RUN_TEST(test_severe_findings_sort_first);
    return UNITY_END();
}
