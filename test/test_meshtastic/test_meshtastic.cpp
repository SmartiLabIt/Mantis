// Host unit tests of the Meshtastic packet reading (lib/MantisCore/src/mantis_meshtastic):
// pio test -e native -f test_meshtastic
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <string.h>
#include <unity.h>

#include "mantis_meshtastic.h"

using namespace mantis::mesh;

void setUp() {}
void tearDown() {}

void test_longfast_channel_hash_is_8() {
    // The well-known hash of the default public channel: "LongFast" with the "AQ==" key.
    uint8_t key[16];
    defaultKey(key);
    TEST_ASSERT_EQUAL_UINT8(8, channelHash("LongFast", key, sizeof(key)));
}

void test_djb2() {
    TEST_ASSERT_EQUAL_UINT32(5381u, djb2(""));
    TEST_ASSERT_EQUAL_UINT32(5381u * 33u + 'a', djb2("a"));
}

void test_eu868_frequencies() {
    // LongFast (250 kHz) has one slot in 869.4-869.65 MHz: its centre.
    TEST_ASSERT_EQUAL_UINT32(869525000u, frequencyHz("LongFast", 250000));
    // 125 kHz: two slots, the channel name picks one.
    const uint32_t f = frequencyHz("LongSlow", 125000);
    TEST_ASSERT_TRUE(f == 869462500u || f == 869587500u);
    TEST_ASSERT_EQUAL_UINT32(869462500u + (djb2("LongSlow") % 2) * 125000u, f);
    // 500 kHz does not fit the band.
    TEST_ASSERT_EQUAL_UINT32(0u, frequencyHz("ShortTurbo", 500000));
    TEST_ASSERT_EQUAL_STRING("LongFast", preset(0).name);
    TEST_ASSERT_EQUAL_UINT8(11, preset(0).sf);
}

void test_header() {
    const uint8_t pkt[16] = {0xFF, 0xFF, 0xFF, 0xFF,  // to: broadcast
                             0x44, 0x33, 0x22, 0x11,  // from 0x11223344
                             0x78, 0x56, 0x34, 0x12,  // id 0x12345678
                             0x63,                    // flags: hop start 3, hop limit 3
                             0x08, 0x00, 0x44};
    Header h;
    TEST_ASSERT_TRUE(parseHeader(pkt, sizeof(pkt), h));
    TEST_ASSERT_EQUAL_UINT32(kBroadcast, h.dest);
    TEST_ASSERT_EQUAL_UINT32(0x11223344u, h.from);
    TEST_ASSERT_EQUAL_UINT32(0x12345678u, h.id);
    TEST_ASSERT_EQUAL_UINT8(3, h.hopLimit());
    TEST_ASSERT_EQUAL_UINT8(3, h.hopStart());
    TEST_ASSERT_EQUAL_UINT8(0, h.hops());
    TEST_ASSERT_FALSE(h.wantAck());
    TEST_ASSERT_EQUAL_UINT8(8, h.channel);
    TEST_ASSERT_EQUAL_UINT8(0x44, h.relayNode);
    Header r;
    TEST_ASSERT_FALSE(parseHeader(pkt, 15, r));
    // Relayed twice: hop start 3, hop limit 1, want-ack set.
    const uint8_t f2[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x69, 0, 0, 0};
    TEST_ASSERT_TRUE(parseHeader(f2, 16, r));
    TEST_ASSERT_EQUAL_UINT8(2, r.hops());
    TEST_ASSERT_TRUE(r.wantAck());
}

void test_nonce_layout() {
    uint8_t n[16];
    nonceFor(0x12345678u, 0xAABBCCDDu, n);
    const uint8_t want[16] = {0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, 0xDD, 0xCC, 0xBB, 0xAA, 0, 0, 0, 0};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, n, 16);
}

void test_data_text() {
    const uint8_t d[] = {0x08, 0x01, 0x12, 0x05, 'h', 'e', 'l', 'l', 'o'};
    Data data;
    TEST_ASSERT_TRUE(parseData(d, sizeof(d), data));
    TEST_ASSERT_EQUAL_UINT32(kPortText, data.portnum);
    TEST_ASSERT_EQUAL_UINT32(5, data.payloadLen);
    TEST_ASSERT_EQUAL_MEMORY("hello", data.payload, 5);
    const uint8_t bad[] = {0x08, 0x01, 0x12, 0x09, 'h'};  // length runs past the end
    TEST_ASSERT_FALSE(parseData(bad, sizeof(bad), data));
    const uint8_t garbage[] = {0xFF, 0xFF, 0xFF};
    TEST_ASSERT_FALSE(parseData(garbage, sizeof(garbage), data));
}

void test_user() {
    const uint8_t u[] = {0x0A, 0x09, '!', 'a', '1', 'b', '2', 'c', '3', 'd', '4',  // id
                         0x12, 0x04, 'B', 'a', 's', 'e',                          // long name
                         0x1A, 0x02, 'B', 'S',                                    // short name
                         0x28, 0x2B,                                              // hw model 43
                         0x38, 0x02};                                             // role router
    User user;
    TEST_ASSERT_TRUE(parseUser(u, sizeof(u), user));
    TEST_ASSERT_EQUAL_STRING("!a1b2c3d4", user.id);
    TEST_ASSERT_EQUAL_STRING("Base", user.longName);
    TEST_ASSERT_EQUAL_STRING("BS", user.shortName);
    TEST_ASSERT_EQUAL_UINT32(43, user.hwModel);
    TEST_ASSERT_EQUAL_STRING("Heltec V3", hwModelName(user.hwModel));
    TEST_ASSERT_EQUAL_STRING("router", roleName(user.role));
}

void test_position() {
    // 45.1234567 N, -9.7654321 (west), 120 m, precision 13 bits (rounded on purpose), 9 satellites.
    const int32_t lat = 451234567, lon = -97654321;
    uint8_t p[32];
    size_t k = 0;
    p[k++] = 0x0D;
    memcpy(p + k, &lat, 4);
    k += 4;
    p[k++] = 0x15;
    memcpy(p + k, &lon, 4);
    k += 4;
    p[k++] = 0x18;
    p[k++] = 120;
    p[k++] = 0x98;  // field 19 (sats), varint: key 152 = 0x98 0x01
    p[k++] = 0x01;
    p[k++] = 9;
    p[k++] = 0xB8;  // field 23 (precision bits): key 184 = 0xB8 0x01
    p[k++] = 0x01;
    p[k++] = 13;
    Position pos;
    TEST_ASSERT_TRUE(parsePosition(p, k, pos));
    TEST_ASSERT_TRUE(pos.hasLatLon);
    TEST_ASSERT_EQUAL_INT32(lat, pos.latI);
    TEST_ASSERT_EQUAL_INT32(lon, pos.lonI);
    TEST_ASSERT_TRUE(pos.hasAlt);
    TEST_ASSERT_EQUAL_INT32(120, pos.altitude);
    TEST_ASSERT_EQUAL_UINT32(9, pos.satsInView);
    TEST_ASSERT_EQUAL_UINT32(13, pos.precisionBits);
    const uint8_t none[] = {0x18, 0x05};  // altitude only: no position
    TEST_ASSERT_TRUE(parsePosition(none, sizeof(none), pos));
    TEST_ASSERT_FALSE(pos.hasLatLon);
    // Serialized by the official Meshtastic protobuf definitions (Python bindings), as a node sends a
    // fixed position on the public channel: latitude/longitude cut to 13 bits plus half a cell, altitude
    // 120 m, time, location source "manual", precision 13. Illustrative coordinates.
    const uint8_t official[] = {0x0D, 0x00, 0x00, 0xE4, 0x1A, 0x15, 0x00, 0x00, 0x74, 0x05, 0x18,
                                0x78, 0x25, 0x80, 0x60, 0x2C, 0x6B, 0x28, 0x01, 0xB8, 0x01, 0x0D};
    TEST_ASSERT_TRUE(parsePosition(official, sizeof(official), pos));
    TEST_ASSERT_TRUE(pos.hasLatLon);
    TEST_ASSERT_EQUAL_INT32(451149824, pos.latI);
    TEST_ASSERT_EQUAL_INT32(91488256, pos.lonI);
    TEST_ASSERT_EQUAL_INT32(120, pos.altitude);
    TEST_ASSERT_EQUAL_UINT32(1798070400u, pos.time);
    TEST_ASSERT_EQUAL_UINT32(13, pos.precisionBits);
    // What a firmware 2.7 node sent over the air for a position from its client while its fixed position
    // was set: the precision only, no coordinates.
    const uint8_t bare[] = {0xB8, 0x01, 0x0D};
    TEST_ASSERT_TRUE(parsePosition(bare, sizeof(bare), pos));
    TEST_ASSERT_FALSE(pos.hasLatLon);
    TEST_ASSERT_EQUAL_UINT32(13, pos.precisionBits);
}

void test_telemetry_device_metrics() {
    const float volts = 4.1f, util = 12.5f;
    uint8_t m[24];
    size_t k = 0;
    m[k++] = 0x08;
    m[k++] = 90;  // battery 90 %
    m[k++] = 0x15;
    memcpy(m + k, &volts, 4);
    k += 4;
    m[k++] = 0x1D;
    memcpy(m + k, &util, 4);
    k += 4;
    m[k++] = 0x28;
    m[k++] = 0xE8;  // uptime 1000 s
    m[k++] = 0x07;
    uint8_t t[32];
    size_t j = 0;
    t[j++] = 0x12;  // field 2: device metrics
    t[j++] = static_cast<uint8_t>(k);
    memcpy(t + j, m, k);
    j += k;
    DeviceMetrics dm;
    TEST_ASSERT_TRUE(parseTelemetry(t, j, dm));
    TEST_ASSERT_TRUE(dm.has);
    TEST_ASSERT_EQUAL_UINT32(90, dm.battery);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 4.1f, dm.voltage);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 12.5f, dm.channelUtil);
    TEST_ASSERT_EQUAL_UINT32(1000, dm.uptime);
    const uint8_t env[] = {0x1A, 0x00};  // environment metrics only
    TEST_ASSERT_TRUE(parseTelemetry(env, sizeof(env), dm));
    TEST_ASSERT_FALSE(dm.has);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_longfast_channel_hash_is_8);
    RUN_TEST(test_djb2);
    RUN_TEST(test_eu868_frequencies);
    RUN_TEST(test_header);
    RUN_TEST(test_nonce_layout);
    RUN_TEST(test_data_text);
    RUN_TEST(test_user);
    RUN_TEST(test_position);
    RUN_TEST(test_telemetry_device_metrics);
    return UNITY_END();
}
