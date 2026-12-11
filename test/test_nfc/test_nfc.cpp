// Host unit tests of the NFC tag identification (lib/MantisCore/src/mantis_nfc):
// pio test -e native -f test_nfc
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_nfc.h"

using mantis::nfc::formatUid;
using mantis::nfc::ndefBuildText;
using mantis::nfc::ndefBuildUri;
using mantis::nfc::ndefDecode;
using mantis::nfc::tagTypeName;

void setUp() {}
void tearDown() {}

void test_tag_types() {
    TEST_ASSERT_EQUAL_STRING("MIFARE Classic 1K", tagTypeName(0x08, 0x0004));
    TEST_ASSERT_EQUAL_STRING("MIFARE Classic 4K", tagTypeName(0x18, 0x0002));
    TEST_ASSERT_EQUAL_STRING("MIFARE Mini", tagTypeName(0x09, 0x0004));
    TEST_ASSERT_EQUAL_STRING("MIFARE Ultralight / NTAG", tagTypeName(0x00, 0x0044));
    TEST_ASSERT_EQUAL_STRING("MIFARE Ultralight", tagTypeName(0x00, 0x0004));
    TEST_ASSERT_EQUAL_STRING("ISO 14443A tag", tagTypeName(0x01, 0x0004));
}

void test_iso14443_4_dominates() {
    // SAK bit 5 marks an ISO 14443-4 smartcard, whatever the low bits say.
    TEST_ASSERT_EQUAL_STRING("ISO 14443-4 (DESFire / bank / passport)", tagTypeName(0x20, 0x0344));
    TEST_ASSERT_EQUAL_STRING("ISO 14443-4 (DESFire / bank / passport)", tagTypeName(0x28, 0x0004));
}

void test_format_uid() {
    const uint8_t uid4[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    char b[32];
    formatUid(uid4, 4, b, sizeof(b));
    TEST_ASSERT_EQUAL_STRING("DE:AD:BE:EF", b);

    const uint8_t uid7[7] = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    formatUid(uid7, 7, b, sizeof(b));
    TEST_ASSERT_EQUAL_STRING("04:11:22:33:44:55:66", b);

    formatUid(uid4, 0, b, sizeof(b));
    TEST_ASSERT_EQUAL_STRING("(none)", b);
}

void test_ndef_uri_roundtrip() {
    uint8_t buf[128];
    const int len = ndefBuildUri("https://example.com/x", buf, sizeof(buf));
    TEST_ASSERT_GREATER_THAN(0, len);
    char out[128];
    TEST_ASSERT_TRUE(ndefDecode(buf, len, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("https://example.com/x", out);
}

void test_ndef_text_roundtrip() {
    uint8_t buf[128];
    const int len = ndefBuildText("Hello NFC", buf, sizeof(buf));
    TEST_ASSERT_GREATER_THAN(0, len);
    char out[128];
    TEST_ASSERT_TRUE(ndefDecode(buf, len, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("Hello NFC", out);
}

void test_ndef_decode_nothing() {
    const uint8_t empty[8] = {0x00, 0x00, 0xFE, 0x00, 0x00, 0x00, 0x00, 0x00};
    char out[32];
    TEST_ASSERT_FALSE(ndefDecode(empty, sizeof(empty), out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("", out);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_tag_types);
    RUN_TEST(test_iso14443_4_dominates);
    RUN_TEST(test_format_uid);
    RUN_TEST(test_ndef_uri_roundtrip);
    RUN_TEST(test_ndef_text_roundtrip);
    RUN_TEST(test_ndef_decode_nothing);
    return UNITY_END();
}
