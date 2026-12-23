// Host unit tests of the LoRa Scanner's plans (lib/MantisCore/src/mantis_lora_scan):
// pio test -e native -f test_lora_scan
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <string.h>
#include <unity.h>

#include "mantis_lora_scan.h"

using namespace mantis::lorascan;

void setUp() {}
void tearDown() {}

namespace {

const Target* findTarget(const Target* t, int n, uint32_t hz, uint32_t bw) {
    for (int i = 0; i < n; ++i)
        if (t[i].freqHz == hz && t[i].bwHz == bw) return &t[i];
    return nullptr;
}

uint32_t meshtasticHz(uint8_t plan, const char* preset) {
    Known k[kMaxKnown];
    const int n = knownOf(plan, k, kMaxKnown);
    for (int i = 0; i < n; ++i)
        if (k[i].net == NetMeshtastic && strcmp(k[i].name, preset) == 0) return k[i].freqHz;
    return 0;
}

}  // namespace

void test_eu868_targets() {
    Target t[kMaxTargets];
    const int n = targetsOf(PlanEu868, t, kMaxTargets);
    TEST_ASSERT_TRUE(n >= 15 && n <= kMaxTargets);
    for (int i = 1; i < n; ++i) TEST_ASSERT_TRUE(t[i - 1].freqHz <= t[i].freqHz);  // up the band
    TEST_ASSERT_EQUAL_UINT32(867100000u, t[0].freqHz);

    const Target* mt = findTarget(t, n, 869525000u, 250000u);  // Meshtastic LongFast & co, MeshCore EU/UK Long
    TEST_ASSERT_NOT_NULL(mt);
    TEST_ASSERT_EQUAL_UINT8(2, mt->nSync);
    TEST_ASSERT_EQUAL_HEX8(0x2B, mt->sync[0]);
    TEST_ASSERT_EQUAL_HEX8(0x12, mt->sync[1]);
    TEST_ASSERT_EQUAL_STRING("Meshtastic / MeshCore", mt->label);

    const Target* lw = findTarget(t, n, 868500000u, 125000u);  // LoRaWAN and the Mantis Messaging default
    TEST_ASSERT_NOT_NULL(lw);
    TEST_ASSERT_EQUAL_UINT8(2, lw->nSync);
    TEST_ASSERT_EQUAL_HEX8(0x34, lw->sync[0]);
    TEST_ASSERT_EQUAL_STRING("LoRaWAN / Mantis", lw->label);

    const Target* mc = findTarget(t, n, 869618000u, 62500u);
    TEST_ASSERT_NOT_NULL(mc);
    TEST_ASSERT_EQUAL_UINT8(1, mc->nSync);
    TEST_ASSERT_EQUAL_STRING("MeshCore", mc->label);
    TEST_ASSERT_NOT_NULL(findTarget(t, n, 869432000u, 62500u));  // MeshCore CZ Narrow
    const Target* rn = findTarget(t, n, 867200000u, 125000u);
    TEST_ASSERT_NOT_NULL(rn);
    TEST_ASSERT_EQUAL_STRING("Reticulum", rn->label);
    TEST_ASSERT_NOT_NULL(findTarget(t, n, 868300000u, 250000u));  // LoRaWAN SF7 at 250 kHz
    TEST_ASSERT_NOT_NULL(findTarget(t, n, 869525000u, 125000u));  // Mantis on 869.525
    TEST_ASSERT_NULL(findTarget(t, n, 869525000u, 500000u));      // ShortTurbo does not fit the EU band
}

void test_meshtastic_frequencies() {
    // The defaults the Meshtastic apps show for LongFast in each region.
    TEST_ASSERT_EQUAL_UINT32(869525000u, meshtasticHz(PlanEu868, "LongFast"));
    TEST_ASSERT_EQUAL_UINT32(906875000u, meshtasticHz(PlanUs915, "LongFast"));
    TEST_ASSERT_EQUAL_UINT32(433875000u, meshtasticHz(PlanEu433, "LongFast"));
    TEST_ASSERT_EQUAL_UINT32(0u, meshtasticHz(PlanEu868, "ShortTurbo"));  // 500 kHz: not in 869.4-869.65
    TEST_ASSERT_TRUE(meshtasticHz(PlanUs915, "ShortTurbo") != 0);
}

void test_other_plans() {
    Target t[kMaxTargets];
    const int us = targetsOf(PlanUs915, t, kMaxTargets);
    TEST_ASSERT_TRUE(us >= 12 && us <= kMaxTargets);
    TEST_ASSERT_NOT_NULL(findTarget(t, us, 903900000u, 125000u));
    TEST_ASSERT_NOT_NULL(findTarget(t, us, 905300000u, 125000u));
    TEST_ASSERT_NOT_NULL(findTarget(t, us, 904600000u, 500000u));
    TEST_ASSERT_NOT_NULL(findTarget(t, us, 910525000u, 62500u));
    TEST_ASSERT_NOT_NULL(findTarget(t, us, 906875000u, 250000u));
    const int eu433 = targetsOf(PlanEu433, t, kMaxTargets);
    TEST_ASSERT_TRUE(eu433 >= 5 && eu433 <= kMaxTargets);
    TEST_ASSERT_NOT_NULL(findTarget(t, eu433, 433175000u, 125000u));
    TEST_ASSERT_NOT_NULL(findTarget(t, eu433, 433875000u, 250000u));
    TEST_ASSERT_EQUAL_STRING("EU 868", planName(PlanEu868));
    TEST_ASSERT_EQUAL_STRING("US 915", planName(PlanUs915));
    TEST_ASSERT_EQUAL_STRING("EU 433", planName(PlanEu433));
}

void test_identify() {
    Known k[8];
    // 869.525 MHz, 250 kHz, SF11: the sync word that decoded tells Meshtastic from MeshCore.
    int n = identify(PlanEu868, 869525000u, 250000u, 11, 0x2B, k, 8);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_UINT8(NetMeshtastic, k[0].net);
    TEST_ASSERT_EQUAL_STRING("LongFast", k[0].name);
    TEST_ASSERT_EQUAL_INT8(0, k[0].preset);
    n = identify(PlanEu868, 869525000u, 250000u, 11, 0x12, k, 8);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_UINT8(NetMeshCore, k[0].net);
    TEST_ASSERT_EQUAL_STRING("EU/UK Long", k[0].name);
    TEST_ASSERT_EQUAL_INT(2, identify(PlanEu868, 869525000u, 250000u, 11, 0, k, 8));  // seen, code unknown
    n = identify(PlanEu868, 869525000u, 250000u, 9, 0, k, 8);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("MediumFast", k[0].name);
    TEST_ASSERT_EQUAL_INT(0, identify(PlanEu868, 869525000u, 250000u, 12, 0, k, 8));  // nothing known there

    // LoRaWAN takes any SF; the Mantis channel is SF9 with 0x12.
    n = identify(PlanEu868, 868100000u, 125000u, 10, 0x34, k, 8);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_UINT8(NetLoRaWan, k[0].net);
    n = identify(PlanEu868, 868100000u, 125000u, 9, 0x12, k, 8);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_UINT8(NetMantis, k[0].net);
    TEST_ASSERT_EQUAL_INT8(0, k[0].preset);
    n = identify(PlanEu868, 869618000u, 62500u, 8, 0x12, k, 8);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("EU/UK Narrow", k[0].name);
    n = identify(PlanEu868, 867200000u, 125000u, 8, 0x12, k, 8);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_UINT8(NetReticulum, k[0].net);
    TEST_ASSERT_EQUAL_INT(0, identify(PlanEu868, 867200000u, 250000u, 8, 0, k, 8));  // other bandwidth
    TEST_ASSERT_EQUAL_STRING("Meshtastic", netName(NetMeshtastic));
}

void test_timing_and_codes() {
    TEST_ASSERT_EQUAL_UINT32(120, sfListenMs(7, 125000));
    TEST_ASSERT_EQUAL_UINT32(520, sfListenMs(12, 125000));
    TEST_ASSERT_EQUAL_UINT32(1040, sfListenMs(12, 62500));
    TEST_ASSERT_EQUAL_UINT32(60, sfListenMs(7, 250000));
    TEST_ASSERT_EQUAL_UINT32(40, sfListenMs(7, 500000));  // never under 40 ms
    TEST_ASSERT_EQUAL_UINT32(8, cadMs(7, 125000));     // 8 symbols of 1.024 ms
    TEST_ASSERT_EQUAL_UINT32(262, cadMs(12, 125000));
    TEST_ASSERT_EQUAL_UINT32(524, cadMs(12, 62500));
    // 4x SF7 (8) + 4x SF8 (16) + SF9..12 (32, 65, 131, 262) + 12 x 4 ms + 25 ms.
    TEST_ASSERT_EQUAL_UINT32(4 * 8 + 4 * 16 + 32 + 65 + 131 + 262 + 48 + 25, hopCycleMs(125000));
    TEST_ASSERT_EQUAL_INT(12, kHopN);
    int sf7 = 0;
    for (uint8_t sf : kHopSf) sf7 += sf == 7 ? 1 : 0;
    TEST_ASSERT_EQUAL_INT(4, sf7);  // the short packets' SFs come round more often
    TEST_ASSERT_EQUAL_HEX8(0x04, bwCode(125000));
    TEST_ASSERT_EQUAL_HEX8(0x03, bwCode(62500));
    TEST_ASSERT_EQUAL_HEX8(0x05, bwCode(250000));
    TEST_ASSERT_EQUAL_HEX8(0x06, bwCode(500000));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_eu868_targets);
    RUN_TEST(test_meshtastic_frequencies);
    RUN_TEST(test_other_plans);
    RUN_TEST(test_identify);
    RUN_TEST(test_timing_and_codes);
    return UNITY_END();
}
