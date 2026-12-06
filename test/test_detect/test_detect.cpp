// Host unit tests of the attack detection (lib/MantisCore/src/mantis_detect): pio test -e native
//
// The attacks cannot be tried on the air without attacking a network, which Mantis never does:
// here they are simulated frame by frame, together with the normal traffic that must not raise
// an alert.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include "mantis_detect.h"

using mantis::detect::Detector;
using mantis::detect::Finding;
using mantis::detect::Kind;

namespace {

std::vector<Finding> g_found;

void collect(const Finding& f, void*) { g_found.push_back(f); }

const uint8_t kAttacker[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
const uint8_t kEveryone[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

void mac(uint8_t* out, uint8_t last) {
    const uint8_t base[6] = {0x04, 0x95, 0xE6, 0x00, 0x00, last};
    memcpy(out, base, 6);
}

void deauths(Detector& d, int idx, uint8_t channel, int n) {
    for (int i = 0; i < n; ++i) d.deauthFrame(idx, channel, kAttacker, kEveryone);
}

}  // namespace

void setUp() { g_found.clear(); }
void tearDown() {}

// ---- deauth flood -------------------------------------------------------------------------------

void test_deauth_few_frames_are_normal() {
    Detector d(collect, nullptr);
    deauths(d, 5, 6, 4);  // a client or two leaving
    d.channelWatched(5, 250, 1000);
    TEST_ASSERT_EQUAL(0, g_found.size());
}

void test_deauth_burst_in_one_hop() {
    Detector d(collect, nullptr);
    deauths(d, 5, 6, 5);
    d.channelWatched(5, 250, 1000);  // 5 in 250 ms: 20 a second
    TEST_ASSERT_EQUAL(1, g_found.size());
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::Deauth), static_cast<int>(g_found[0].kind));
    TEST_ASSERT_EQUAL(6, g_found[0].channel);
    TEST_ASSERT_EQUAL(20, g_found[0].count);
    TEST_ASSERT_EQUAL_MEMORY(kAttacker, g_found[0].mac, 6);
    TEST_ASSERT_EQUAL_MEMORY(kEveryone, g_found[0].mac2, 6);
}

void test_deauth_slow_rate_on_a_locked_channel() {
    Detector d(collect, nullptr);
    deauths(d, 0, 1, 6);
    d.channelWatched(0, 1000, 1000);  // 6 a second: below the rate
    TEST_ASSERT_EQUAL(0, g_found.size());
    deauths(d, 0, 1, 12);
    d.channelWatched(0, 1000, 2000);
    TEST_ASSERT_EQUAL(1, g_found.size());
    TEST_ASSERT_EQUAL(12, g_found[0].count);
}

void test_deauth_told_once_every_ten_seconds() {
    Detector d(collect, nullptr);
    deauths(d, 2, 3, 50);
    d.channelWatched(2, 1000, 1000);
    deauths(d, 2, 3, 50);
    d.channelWatched(2, 1000, 5000);   // the same attack, 4 s later: not told again
    TEST_ASSERT_EQUAL(1, g_found.size());
    deauths(d, 2, 3, 50);
    d.channelWatched(2, 1000, 11500);  // more than 10 s after: told again
    TEST_ASSERT_EQUAL(2, g_found.size());
}

void test_deauth_counts_restart_after_each_watch() {
    Detector d(collect, nullptr);
    for (int hop = 0; hop < 10; ++hop) {  // 2 frames per hop for 10 hops: never 5 in one
        deauths(d, 4, 5, 2);
        d.channelWatched(4, 250, 1000 + hop * 3250);
    }
    TEST_ASSERT_EQUAL(0, g_found.size());
}

void test_deauth_channels_are_separate() {
    Detector d(collect, nullptr);
    deauths(d, 0, 1, 3);
    deauths(d, 10, 11, 3);
    d.channelWatched(0, 250, 1000);
    d.channelWatched(10, 250, 1000);
    TEST_ASSERT_EQUAL(0, g_found.size());
}

// ---- evil twin ----------------------------------------------------------------------------------

void test_twin_open_copy_of_a_protected_network() {
    Detector d(collect, nullptr);
    uint8_t home[6], fake[6];
    mac(home, 1);
    mac(fake, 2);
    d.accessPoint(home, "Home", true, 6, 1000);
    d.accessPoint(fake, "Home", false, 11, 2000);
    TEST_ASSERT_EQUAL(1, g_found.size());
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::EvilTwin), static_cast<int>(g_found[0].kind));
    TEST_ASSERT_EQUAL_STRING("Home", g_found[0].ssid);
    TEST_ASSERT_EQUAL_MEMORY(fake, g_found[0].mac, 6);   // the open one
    TEST_ASSERT_EQUAL_MEMORY(home, g_found[0].mac2, 6);  // the protected one
    TEST_ASSERT_EQUAL(11, g_found[0].channel);
}

void test_twin_told_once() {
    Detector d(collect, nullptr);
    uint8_t home[6], fake[6];
    mac(home, 1);
    mac(fake, 2);
    for (uint32_t t = 0; t < 50000; t += 100) {  // beacons of both, ten a second, for 50 s
        d.accessPoint(home, "Home", true, 6, t);
        d.accessPoint(fake, "Home", false, 11, t);
    }
    TEST_ASSERT_EQUAL(1, g_found.size());
}

void test_twin_mesh_of_protected_access_points_is_normal() {
    Detector d(collect, nullptr);
    uint8_t a[6], b[6], c[6];
    mac(a, 1);
    mac(b, 2);
    mac(c, 3);
    d.accessPoint(a, "Office", true, 1, 1000);
    d.accessPoint(b, "Office", true, 6, 1000);
    d.accessPoint(c, "Office", true, 11, 1000);
    TEST_ASSERT_EQUAL(0, g_found.size());
}

void test_twin_ignores_access_points_long_gone() {
    Detector d(collect, nullptr);
    uint8_t home[6], cafe[6];
    mac(home, 1);
    mac(cafe, 2);
    d.accessPoint(home, "Guest", true, 6, 1000);
    d.accessPoint(cafe, "Guest", false, 1, 1000 + 120000);  // two minutes later, somewhere else
    TEST_ASSERT_EQUAL(0, g_found.size());
}

void test_hidden_networks_are_not_compared() {
    Detector d(collect, nullptr);
    uint8_t a[6], b[6];
    mac(a, 1);
    mac(b, 2);
    d.accessPoint(a, "", true, 1, 1000);
    d.accessPoint(b, "", false, 1, 1000);
    TEST_ASSERT_EQUAL(0, g_found.size());
}

// ---- karma --------------------------------------------------------------------------------------

void test_karma_access_point_with_many_names() {
    Detector d(collect, nullptr);
    uint8_t ap[6];
    mac(ap, 9);
    d.accessPoint(ap, "Airport WiFi", false, 6, 1000);
    d.accessPoint(ap, "Starbucks", false, 6, 1100);
    d.accessPoint(ap, "HomeNet", false, 6, 1200);
    TEST_ASSERT_EQUAL(0, g_found.size());  // three names: not yet
    d.accessPoint(ap, "Hotel Guest", false, 6, 1300);
    TEST_ASSERT_EQUAL(1, g_found.size());
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::Karma), static_cast<int>(g_found[0].kind));
    TEST_ASSERT_EQUAL(4, g_found[0].count);
    TEST_ASSERT_EQUAL_MEMORY(ap, g_found[0].mac, 6);
    d.accessPoint(ap, "Library", false, 6, 1400);
    TEST_ASSERT_EQUAL(1, g_found.size());  // told once
}

void test_karma_not_for_one_name_repeated() {
    Detector d(collect, nullptr);
    uint8_t ap[6];
    mac(ap, 9);
    for (int i = 0; i < 100; ++i) d.accessPoint(ap, "Home", true, 6, 1000 + i * 100);
    TEST_ASSERT_EQUAL(0, g_found.size());
}

// ---- beacon flood -------------------------------------------------------------------------------

void addAps(Detector& d, int first, int n, uint32_t t) {
    for (int i = 0; i < n; ++i) {
        uint8_t m[6] = {0x02, 0x00, 0x00, 0x00, static_cast<uint8_t>((first + i) >> 8), static_cast<uint8_t>(first + i)};
        char name[16];
        snprintf(name, sizeof(name), "net%d", first + i);
        d.accessPoint(m, name, true, 6, t);
    }
}

void test_flood_not_while_learning() {
    Detector d(collect, nullptr);
    d.reset(0);
    addAps(d, 0, 80, 1000);  // a crowded street at the start: everything is new
    d.tick(10000);
    d.tick(20000);
    TEST_ASSERT_EQUAL(0, g_found.size());
}

void test_flood_after_learning() {
    Detector d(collect, nullptr);
    d.reset(0);
    d.tick(10000);
    d.tick(20000);
    d.tick(30000);
    addAps(d, 0, 29, 31000);
    d.tick(40000);
    TEST_ASSERT_EQUAL(0, g_found.size());  // 29 new: below the limit
    addAps(d, 100, 35, 41000);
    d.tick(50000);
    TEST_ASSERT_EQUAL(1, g_found.size());
    TEST_ASSERT_EQUAL(static_cast<int>(Kind::BeaconFlood), static_cast<int>(g_found[0].kind));
    TEST_ASSERT_EQUAL(35, g_found[0].count);
}

void test_flood_quiet_after_telling() {
    Detector d(collect, nullptr);
    d.reset(0);
    d.tick(10000);
    d.tick(20000);
    d.tick(30000);
    addAps(d, 0, 40, 31000);
    d.tick(40000);
    addAps(d, 200, 40, 41000);
    d.tick(50000);  // still flooding, 10 s later: not told again
    TEST_ASSERT_EQUAL(1, g_found.size());
}

void test_known_access_points_are_not_new() {
    Detector d(collect, nullptr);
    d.reset(0);
    addAps(d, 0, 20, 1000);
    d.tick(10000);
    d.tick(20000);
    d.tick(30000);
    for (int round = 0; round < 5; ++round) addAps(d, 0, 20, 31000 + round * 1000);  // the same 20
    d.tick(40000);
    TEST_ASSERT_EQUAL(0, g_found.size());
    TEST_ASSERT_EQUAL(20, d.accessPoints());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_deauth_few_frames_are_normal);
    RUN_TEST(test_deauth_burst_in_one_hop);
    RUN_TEST(test_deauth_slow_rate_on_a_locked_channel);
    RUN_TEST(test_deauth_told_once_every_ten_seconds);
    RUN_TEST(test_deauth_counts_restart_after_each_watch);
    RUN_TEST(test_deauth_channels_are_separate);
    RUN_TEST(test_twin_open_copy_of_a_protected_network);
    RUN_TEST(test_twin_told_once);
    RUN_TEST(test_twin_mesh_of_protected_access_points_is_normal);
    RUN_TEST(test_twin_ignores_access_points_long_gone);
    RUN_TEST(test_hidden_networks_are_not_compared);
    RUN_TEST(test_karma_access_point_with_many_names);
    RUN_TEST(test_karma_not_for_one_name_repeated);
    RUN_TEST(test_flood_not_while_learning);
    RUN_TEST(test_flood_after_learning);
    RUN_TEST(test_flood_quiet_after_telling);
    RUN_TEST(test_known_access_points_are_not_new);
    return UNITY_END();
}
