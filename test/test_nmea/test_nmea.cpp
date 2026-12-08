// Host unit tests of the NMEA 0183 parser (lib/MantisCore/src/mantis_nmea):
// pio test -e native -f test_nmea
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "mantis_nmea.h"

using mantis::nmea::Fix;
using mantis::nmea::Parser;

void setUp() {}
void tearDown() {}

// Build "$<body>*HH" with a correct checksum and parse it as one sentence.
static bool parseBody(Parser& p, const char* body) {
    uint8_t sum = 0;
    for (const char* c = body; *c; ++c) sum ^= static_cast<uint8_t>(*c);
    char line[160];
    snprintf(line, sizeof(line), "$%s*%02X", body, sum);
    return p.parseSentence(line);
}

// Build "$<body>*HH\r\n" and feed it byte by byte; returns completed-sentence count.
static int feedBody(Parser& p, const char* body) {
    uint8_t sum = 0;
    for (const char* c = body; *c; ++c) sum ^= static_cast<uint8_t>(*c);
    char line[160];
    snprintf(line, sizeof(line), "$%s*%02X\r\n", body, sum);
    return p.feed(line, strlen(line));
}

void test_checksum() {
    // Canonical GGA example with its known-good checksum.
    TEST_ASSERT_TRUE(Parser::checksumOk(
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47"));
    // Same body, wrong checksum.
    TEST_ASSERT_FALSE(Parser::checksumOk(
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*00"));
    TEST_ASSERT_FALSE(Parser::checksumOk("GPGGA,no-dollar*47"));  // no '$'
    TEST_ASSERT_FALSE(Parser::checksumOk("$GPGGA,no-star"));      // no '*'
}

void test_gga() {
    Parser p;
    TEST_ASSERT_TRUE(p.parseSentence(
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47"));
    const Fix& f = p.fix();
    TEST_ASSERT_TRUE(f.valid);
    TEST_ASSERT_EQUAL_UINT8(1, f.quality);
    TEST_ASSERT_EQUAL_UINT8(8, f.satellites);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 48.1173f, static_cast<float>(f.lat));
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 11.51667f, static_cast<float>(f.lon));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 545.4f, f.altitude);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.9f, f.hdop);
    TEST_ASSERT_TRUE(f.hasTime);
    TEST_ASSERT_EQUAL_UINT8(12, f.hour);
    TEST_ASSERT_EQUAL_UINT8(35, f.minute);
    TEST_ASSERT_EQUAL_UINT8(19, f.second);
}

void test_rmc() {
    Parser p;
    TEST_ASSERT_TRUE(p.parseSentence(
        "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A"));
    const Fix& f = p.fix();
    TEST_ASSERT_TRUE(f.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 48.1173f, static_cast<float>(f.lat));
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 11.51667f, static_cast<float>(f.lon));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 22.4f, f.speedKnots);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 84.4f, f.courseDeg);
    TEST_ASSERT_TRUE(f.hasDate);
    // The parser maps the two-digit year as 2000 + yy (correct for a device used this century);
    // this canonical sample's date "230394" is historical, so it reads back as 2094.
    TEST_ASSERT_EQUAL_UINT16(2094, f.year);
    TEST_ASSERT_EQUAL_UINT8(3, f.month);
    TEST_ASSERT_EQUAL_UINT8(23, f.day);
}

void test_rmc_void_is_invalid() {
    Parser p;
    TEST_ASSERT_TRUE(parseBody(p, "GPRMC,081836,V,,,,,,,230394,,"));
    TEST_ASSERT_FALSE(p.fix().valid);   // status 'V' = navigation receiver warning
    TEST_ASSERT_TRUE(p.fix().hasDate);  // date is still filled
}

void test_gga_no_fix() {
    Parser p;
    TEST_ASSERT_TRUE(parseBody(p, "GPGGA,123519,,,,,0,00,,,M,,M,,"));
    const Fix& f = p.fix();
    TEST_ASSERT_FALSE(f.valid);
    TEST_ASSERT_EQUAL_UINT8(0, f.quality);
    TEST_ASSERT_EQUAL_UINT8(0, f.satellites);
}

void test_stream_and_hemisphere() {
    Parser p;
    // Southern + western hemisphere, fed byte by byte with CR/LF.
    int n = feedBody(p, "GPGGA,000000,3345.600,S,07030.100,W,1,05,1.2,10.0,M,,M,,");
    TEST_ASSERT_EQUAL_INT(1, n);
    const Fix& f = p.fix();
    TEST_ASSERT_TRUE(f.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, -33.76f, static_cast<float>(f.lat));
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, -70.50167f, static_cast<float>(f.lon));
}

void test_gsv_in_view_and_snr() {
    Parser p;
    // Burst message 1 of 2: 7 satellites in view, SNRs 32, 38, 25, 41.
    TEST_ASSERT_TRUE(parseBody(p, "GPGSV,2,1,07,03,30,111,32,04,45,270,38,06,20,010,25,13,60,292,41"));
    TEST_ASSERT_EQUAL_UINT8(7, p.fix().inView);
    TEST_ASSERT_EQUAL_UINT8(41, p.fix().bestSnr);
    // Message 2 of the same burst: weaker sats (one SNR blank); the best SNR holds at 41.
    TEST_ASSERT_TRUE(parseBody(p, "GPGSV,2,2,07,19,15,120,20,22,05,310,18,27,02,045,"));
    TEST_ASSERT_EQUAL_UINT8(7, p.fix().inView);
    TEST_ASSERT_EQUAL_UINT8(41, p.fix().bestSnr);
    // A fresh burst (message 1) restarts the SNR accumulation.
    TEST_ASSERT_TRUE(parseBody(p, "GPGSV,1,1,03,03,30,111,15,04,45,270,,06,20,010,"));
    TEST_ASSERT_EQUAL_UINT8(3, p.fix().inView);
    TEST_ASSERT_EQUAL_UINT8(15, p.fix().bestSnr);
}

void test_to_unix_utc() {
    using mantis::nmea::toUnixUtc;
    Fix f;
    f.hasDate = true;
    f.hasTime = true;
    f.year = 2024;
    f.month = 1;
    f.day = 1;  // 2024-01-01 00:00:00 UTC
    TEST_ASSERT_EQUAL_INT(1704067200, static_cast<int>(toUnixUtc(f)));
    f.year = 2000;  // 2000-01-01 00:00:00 UTC
    TEST_ASSERT_EQUAL_INT(946684800, static_cast<int>(toUnixUtc(f)));
    f.year = 2026;
    f.month = 12;
    f.day = 8;
    f.hour = 18;
    f.minute = 30;
    f.second = 9;  // later than the 2024 epoch
    TEST_ASSERT_TRUE(toUnixUtc(f) > 1704067200);
    Fix g;  // no date/time
    TEST_ASSERT_EQUAL_INT(-1, static_cast<int>(toUnixUtc(g)));
}

void test_bad_checksum_and_noise_ignored() {
    Parser p;
    const char* junk = "noise before\r\n"
                       "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*00\r\n";
    int n = p.feed(junk, strlen(junk));
    TEST_ASSERT_EQUAL_INT(0, n);        // wrong checksum: nothing accepted
    TEST_ASSERT_FALSE(p.fix().valid);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_checksum);
    RUN_TEST(test_gga);
    RUN_TEST(test_rmc);
    RUN_TEST(test_rmc_void_is_invalid);
    RUN_TEST(test_gga_no_fix);
    RUN_TEST(test_stream_and_hemisphere);
    RUN_TEST(test_gsv_in_view_and_snr);
    RUN_TEST(test_to_unix_utc);
    RUN_TEST(test_bad_checksum_and_noise_ignored);
    return UNITY_END();
}
