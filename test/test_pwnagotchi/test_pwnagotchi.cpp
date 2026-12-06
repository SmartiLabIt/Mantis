// Host unit tests of the Pwnagotchi beacon detection (lib/MantisCore/src/mantis_pwnagotchi):
// pio test -e native
//
// A Pwnagotchi advertisement beacon is reproduced byte by byte here, so the parsing is checked
// without a radio.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>
#include <string>

#include "mantis_pwnagotchi.h"

using mantis::pwnagotchi::Advert;
using mantis::pwnagotchi::jsonString;
using mantis::pwnagotchi::jsonUInt;
using mantis::pwnagotchi::parseBeacon;
using mantis::pwnagotchi::Peers;

namespace {

const uint8_t kMacA[6] = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x01};
const uint8_t kMacB[6] = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x02};

// Build a beacon frame carrying `json` in one ID-222 element (chunk index 0). Returns the length.
uint16_t makeBeacon(uint8_t* f, const uint8_t* src, const char* json) {
    memset(f, 0, 36);
    f[0] = 0x80;              // beacon
    memset(f + 4, 0xFF, 6);   // addr1 broadcast
    memcpy(f + 10, src, 6);   // addr2 source
    memcpy(f + 16, src, 6);   // addr3 bssid
    int i = 36;
    f[i++] = 0;               // SSID element, length 0 (hidden)
    f[i++] = 0;
    const int jl = static_cast<int>(strlen(json));
    f[i++] = 222;             // Pwnagotchi element
    f[i++] = static_cast<uint8_t>(jl + 1);
    f[i++] = 0;               // chunk index
    memcpy(f + i, json, jl);
    i += jl;
    return static_cast<uint16_t>(i);
}

// Append one more ID-222 element with the given chunk index and bytes.
uint16_t appendChunk(uint8_t* f, uint16_t len, uint8_t index, const char* bytes) {
    int i = len;
    const int bl = static_cast<int>(strlen(bytes));
    f[i++] = 222;
    f[i++] = static_cast<uint8_t>(bl + 1);
    f[i++] = index;
    memcpy(f + i, bytes, bl);
    i += bl;
    return static_cast<uint16_t>(i);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_parse_advert() {
    const char* json =
        "{\"name\":\"preppy\",\"version\":\"1.5.5\",\"pwnd_run\":3,\"pwnd_tot\":128,\"uptime\":4200}";
    uint8_t f[256];
    const uint16_t n = makeBeacon(f, kMacA, json);
    const Advert a = parseBeacon(f, n);
    TEST_ASSERT_TRUE(a.valid);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(kMacA, a.mac, 6);
    TEST_ASSERT_EQUAL_STRING("preppy", a.name);
    TEST_ASSERT_EQUAL_STRING("1.5.5", a.version);
    TEST_ASSERT_TRUE(a.hasPwndTot);
    TEST_ASSERT_EQUAL_UINT32(128, a.pwndTot);
    TEST_ASSERT_TRUE(a.hasPwndRun);
    TEST_ASSERT_EQUAL_UINT32(3, a.pwndRun);
    TEST_ASSERT_EQUAL_UINT32(4200, a.uptime);
}

void test_ordinary_beacon_is_not_a_pwnagotchi() {
    // A normal beacon: an SSID element, no ID-222.
    uint8_t f[64];
    memset(f, 0, 36);
    f[0] = 0x80;
    memset(f + 4, 0xFF, 6);
    memcpy(f + 10, kMacA, 6);
    int i = 36;
    f[i++] = 0;  // SSID element
    f[i++] = 4;
    memcpy(f + i, "Home", 4);
    i += 4;
    const Advert a = parseBeacon(f, static_cast<uint16_t>(i));
    TEST_ASSERT_FALSE(a.valid);
}

void test_id222_without_pwn_keys_is_ignored() {
    // An ID-222 element whose JSON has none of the Pwnagotchi keys.
    const char* json = "{\"hello\":\"world\",\"n\":7}";
    uint8_t f[128];
    const uint16_t n = makeBeacon(f, kMacA, json);
    const Advert a = parseBeacon(f, n);
    TEST_ASSERT_FALSE(a.valid);
}

void test_not_a_beacon_subtype() {
    // Same payload but a probe-request subtype (0x40): must be refused.
    const char* json = "{\"pwnd_tot\":1}";
    uint8_t f[128];
    const uint16_t n = makeBeacon(f, kMacA, json);
    f[0] = 0x40;
    const Advert a = parseBeacon(f, n);
    TEST_ASSERT_FALSE(a.valid);
}

void test_json_helpers() {
    const char* json =
        "{\"name\":\"a\\\"b\",\"grid_version\":\"1.10.3\",\"version\":\"2.0\",\"pwnd_tot\":42}";
    char s[33];
    TEST_ASSERT_TRUE(jsonString(json, "name", s, sizeof(s)));
    TEST_ASSERT_EQUAL_STRING("a\"b", s);  // the escaped quote is kept as a literal byte
    // "version" must not be matched inside "grid_version".
    TEST_ASSERT_TRUE(jsonString(json, "version", s, sizeof(s)));
    TEST_ASSERT_EQUAL_STRING("2.0", s);
    TEST_ASSERT_TRUE(jsonString(json, "grid_version", s, sizeof(s)));
    TEST_ASSERT_EQUAL_STRING("1.10.3", s);
    uint32_t v = 0;
    TEST_ASSERT_TRUE(jsonUInt(json, "pwnd_tot", &v));
    TEST_ASSERT_EQUAL_UINT32(42, v);
    TEST_ASSERT_FALSE(jsonUInt(json, "missing", &v));
}

void test_multichunk_reassembly() {
    // A long advertisement split over two ID-222 elements.
    uint8_t f[256];
    uint16_t n = makeBeacon(f, kMacA, "{\"name\":\"longname\",\"pwnd_tot\":9,");
    n = appendChunk(f, n, 1, "\"version\":\"1.5.5\"}");
    const Advert a = parseBeacon(f, n);
    TEST_ASSERT_TRUE(a.valid);
    TEST_ASSERT_EQUAL_STRING("longname", a.name);
    TEST_ASSERT_EQUAL_STRING("1.5.5", a.version);
    TEST_ASSERT_EQUAL_UINT32(9, a.pwndTot);
}

void test_peers_dedup_and_update() {
    Peers peers;
    peers.reset();
    uint8_t f[256];

    uint16_t n = makeBeacon(f, kMacA, "{\"name\":\"preppy\",\"pwnd_tot\":100}");
    TEST_ASSERT_EQUAL(0, peers.add(parseBeacon(f, n), 1, -40, 1000));

    // same unit, later, more handshakes
    n = makeBeacon(f, kMacA, "{\"name\":\"preppy\",\"pwnd_tot\":105}");
    TEST_ASSERT_EQUAL(0, peers.add(parseBeacon(f, n), 1, -42, 5000));

    TEST_ASSERT_EQUAL(1, peers.count());
    const Peers::Peer& p = peers.at(0);
    TEST_ASSERT_EQUAL_STRING("preppy", p.name);
    TEST_ASSERT_EQUAL_UINT32(105, p.pwndTot);
    TEST_ASSERT_EQUAL_UINT32(2, p.adverts);
    TEST_ASSERT_EQUAL_UINT32(1000, p.firstSeenMs);
    TEST_ASSERT_EQUAL_UINT32(5000, p.lastSeenMs);
    TEST_ASSERT_EQUAL_INT8(-42, p.rssi);
}

void test_peers_distinct_units() {
    Peers peers;
    peers.reset();
    uint8_t f[256];
    uint16_t n = makeBeacon(f, kMacA, "{\"name\":\"a\",\"pwnd_tot\":1}");
    peers.add(parseBeacon(f, n), 1, -40, 1000);
    n = makeBeacon(f, kMacB, "{\"name\":\"b\",\"pwnd_tot\":2}");
    peers.add(parseBeacon(f, n), 6, -50, 2000);
    TEST_ASSERT_EQUAL(2, peers.count());
}

void test_invalid_advert_not_added() {
    Peers peers;
    peers.reset();
    Advert bad;  // valid == false
    TEST_ASSERT_EQUAL(-1, peers.add(bad, 1, -40, 1000));
    TEST_ASSERT_EQUAL(0, peers.count());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_parse_advert);
    RUN_TEST(test_ordinary_beacon_is_not_a_pwnagotchi);
    RUN_TEST(test_id222_without_pwn_keys_is_ignored);
    RUN_TEST(test_not_a_beacon_subtype);
    RUN_TEST(test_json_helpers);
    RUN_TEST(test_multichunk_reassembly);
    RUN_TEST(test_peers_dedup_and_update);
    RUN_TEST(test_peers_distinct_units);
    RUN_TEST(test_invalid_advert_not_added);
    return UNITY_END();
}
