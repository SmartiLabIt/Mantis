// Host unit tests of the WiGLE CSV formatting (lib/MantisCore/src/mantis_wigle):
// pio test -e native -f test_wigle
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_wigle.h"

using namespace mantis;

void setUp() {}
void tearDown() {}

void test_capabilities() {
    char b[48];
    wigle::capabilities(0, false, b, sizeof(b));  // OPEN
    TEST_ASSERT_EQUAL_STRING("[ESS]", b);
    wigle::capabilities(3, false, b, sizeof(b));  // WPA2_PSK
    TEST_ASSERT_EQUAL_STRING("[WPA2-PSK-CCMP][ESS]", b);
    wigle::capabilities(3, true, b, sizeof(b));   // WPA2_PSK + WPS
    TEST_ASSERT_EQUAL_STRING("[WPA2-PSK-CCMP][WPS][ESS]", b);
    wigle::capabilities(1, false, b, sizeof(b));  // WEP
    TEST_ASSERT_EQUAL_STRING("[WEP][ESS]", b);
}

void test_header() {
    char b[256];
    const int w = wigle::header(b, sizeof(b));
    TEST_ASSERT_GREATER_THAN(0, w);
    TEST_ASSERT_NOT_NULL(strstr(b, "WigleWifi-1.4"));
    TEST_ASSERT_NOT_NULL(strstr(b, "MAC,SSID,AuthMode,FirstSeen,Channel,RSSI"));
}

void test_row_exact() {
    const uint8_t bssid[6] = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x01};
    char b[160];
    const int w = wigle::row(b, sizeof(b), bssid, "MyAP", "[WPA2-PSK-CCMP][ESS]",
                             "2026-12-08 18:30:09", 6, -55, 41.961949, 12.792165, 141, 8);
    TEST_ASSERT_GREATER_THAN(0, w);
    TEST_ASSERT_EQUAL_STRING(
        "DE:AD:BE:EF:00:01,MyAP,[WPA2-PSK-CCMP][ESS],2026-12-08 18:30:09,6,-55,"
        "41.961949,12.792165,141,8,WIFI\r\n",
        b);
}

void test_row_negative_coords() {
    const uint8_t bssid[6] = {1, 2, 3, 4, 5, 6};
    char b[160];
    wigle::row(b, sizeof(b), bssid, "x", "[ESS]", "t", 11, -80, -33.760000, -70.501670, 10, 20);
    TEST_ASSERT_NOT_NULL(strstr(b, ",-33.760000,-70.501670,"));
}

void test_row_quotes_ssid_with_comma() {
    const uint8_t bssid[6] = {1, 2, 3, 4, 5, 6};
    char b[160];
    wigle::row(b, sizeof(b), bssid, "a,b", "[ESS]", "t", 1, -40, 1.0, 2.0, 0, 5);
    TEST_ASSERT_NOT_NULL(strstr(b, ",\"a,b\","));   // the SSID field is quoted
}

void test_row_doubles_inner_quote() {
    const uint8_t bssid[6] = {1, 2, 3, 4, 5, 6};
    char b[160];
    wigle::row(b, sizeof(b), bssid, "a\"b", "[ESS]", "t", 1, -40, 1.0, 2.0, 0, 5);
    TEST_ASSERT_NOT_NULL(strstr(b, ",\"a\"\"b\","));  // the inner quote is doubled and the field quoted
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_capabilities);
    RUN_TEST(test_header);
    RUN_TEST(test_row_exact);
    RUN_TEST(test_row_negative_coords);
    RUN_TEST(test_row_quotes_ssid_with_comma);
    RUN_TEST(test_row_doubles_inner_quote);
    return UNITY_END();
}
