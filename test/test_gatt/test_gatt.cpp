// Host unit tests of the GATT helpers (lib/MantisCore/src/mantis_gatt): pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_gatt.h"

using namespace mantis::gatt;

void setUp() {}
void tearDown() {}

void test_short_uuid_full_form() {
    TEST_ASSERT_EQUAL_UINT16(0x180F, shortUuid("0000180f-0000-1000-8000-00805f9b34fb"));
    TEST_ASSERT_EQUAL_UINT16(0x2A19, shortUuid("00002A19-0000-1000-8000-00805F9B34FB"));  // upper case
}

void test_short_uuid_short_form() {
    TEST_ASSERT_EQUAL_UINT16(0x180F, shortUuid("180f"));
    TEST_ASSERT_EQUAL_UINT16(0x2A00, shortUuid("2a00"));
}

void test_short_uuid_rejects_non_base() {
    // A vendor 128-bit UUID (not the Bluetooth base) has no 16-bit short form.
    TEST_ASSERT_EQUAL_UINT16(0, shortUuid("8fe5b3d5-2e7f-4a98-2a48-7acc60fe0000"));
    TEST_ASSERT_EQUAL_UINT16(0, shortUuid(""));
    TEST_ASSERT_EQUAL_UINT16(0, shortUuid(nullptr));
    TEST_ASSERT_EQUAL_UINT16(0, shortUuid("zzzz"));
}

void test_uuid_name() {
    TEST_ASSERT_EQUAL_STRING("Battery", uuidName(0x180F));
    TEST_ASSERT_EQUAL_STRING("Battery Level", uuidName(0x2A19));
    TEST_ASSERT_EQUAL_STRING("Device Information", uuidName(0x180A));
    TEST_ASSERT_EQUAL_STRING("", uuidName(0x1234));
}

void test_props_text() {
    char b[24];
    propsText(PropRead | PropNotify, b, sizeof(b));
    TEST_ASSERT_EQUAL_STRING("R N", b);
    propsText(PropRead | PropWrite | PropWriteNR | PropNotify | PropIndicate | PropBroadcast, b, sizeof(b));
    TEST_ASSERT_EQUAL_STRING("R W Wnr N I B", b);
    propsText(0, b, sizeof(b));
    TEST_ASSERT_EQUAL_STRING("", b);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_short_uuid_full_form);
    RUN_TEST(test_short_uuid_short_form);
    RUN_TEST(test_short_uuid_rejects_non_base);
    RUN_TEST(test_uuid_name);
    RUN_TEST(test_props_text);
    return UNITY_END();
}
