// Host unit tests of the LoRa Messaging frame (lib/MantisCore/src/mantis_loramsg):
// pio test -e native -f test_loramsg
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <string.h>
#include <unity.h>

#include "mantis_loramsg.h"

using namespace mantis::loramsg;

void setUp() {}
void tearDown() {}

void test_header_round_trip() {
    Header h;
    h.type = Text;
    h.chan = channelId("field");
    h.src = 0xA1B2C3D4u;
    h.nonce = 0x01020304u;
    uint8_t buf[kHeaderLen + kTagLen] = {};
    TEST_ASSERT_EQUAL_UINT32(kHeaderLen, packHeader(h, buf));
    TEST_ASSERT_EQUAL_UINT8('M', buf[0]);
    TEST_ASSERT_EQUAL_UINT8('X', buf[1]);
    TEST_ASSERT_EQUAL_UINT8(0xD4, buf[5]);  // little endian
    Header r;
    TEST_ASSERT_TRUE(parseHeader(buf, sizeof(buf), r));
    TEST_ASSERT_EQUAL_UINT8(Text, r.type);
    TEST_ASSERT_EQUAL_UINT8(h.chan, r.chan);
    TEST_ASSERT_EQUAL_UINT32(h.src, r.src);
    TEST_ASSERT_EQUAL_UINT32(h.nonce, r.nonce);
}

void test_header_rejects_other_frames() {
    uint8_t buf[kHeaderLen + kTagLen] = {};
    Header r;
    TEST_ASSERT_FALSE(parseHeader(buf, sizeof(buf), r));  // no magic
    Header h;
    h.type = Ack;
    packHeader(h, buf);
    TEST_ASSERT_FALSE(parseHeader(buf, kHeaderLen + kTagLen - 1, r));  // no room for the tag
    buf[2] = 2;
    TEST_ASSERT_FALSE(parseHeader(buf, sizeof(buf), r));  // another version
}

void test_iv_is_unique_per_sender_and_nonce() {
    Header a, b;
    a.src = b.src = 7;
    a.nonce = 1;
    b.nonce = 2;
    uint8_t ia[12], ib[12];
    ivFor(a, ia);
    ivFor(b, ib);
    TEST_ASSERT_TRUE(memcmp(ia, ib, 12) != 0);
    a.nonce = 2;
    a.type = Ack;
    b.type = Text;
    ivFor(a, ia);
    ivFor(b, ib);
    TEST_ASSERT_TRUE(memcmp(ia, ib, 12) != 0);  // the type is in the nonce too
}

void test_text_round_trip() {
    uint8_t body[200];
    const size_t n = packText("Base", "ciao dal campo", body, sizeof(body));
    TEST_ASSERT_EQUAL_UINT32(1 + 4 + 14, n);
    char name[16], text[151];
    TEST_ASSERT_TRUE(parseText(body, n, name, sizeof(name), text, sizeof(text)));
    TEST_ASSERT_EQUAL_STRING("Base", name);
    TEST_ASSERT_EQUAL_STRING("ciao dal campo", text);
}

void test_text_limits() {
    uint8_t body[200];
    char longText[kMaxText + 2];
    memset(longText, 'a', sizeof(longText) - 1);
    longText[sizeof(longText) - 1] = '\0';  // 151 characters
    TEST_ASSERT_EQUAL_UINT32(0, packText("x", longText, body, sizeof(body)));
    TEST_ASSERT_EQUAL_UINT32(0, packText("x", "", body, sizeof(body)));                    // empty text
    TEST_ASSERT_EQUAL_UINT32(0, packText("a name of 16 chs", "hi", body, sizeof(body)));  // name too long
    char name[16], text[151];
    const uint8_t bad[] = {5, 'a', 'b'};  // claims a 5-byte name
    TEST_ASSERT_FALSE(parseText(bad, sizeof(bad), name, sizeof(name), text, sizeof(text)));
}

void test_text_control_characters_are_blanked() {
    uint8_t body[] = {1, 'A', 'h', '\n', 'i'};
    char name[16], text[151];
    TEST_ASSERT_TRUE(parseText(body, sizeof(body), name, sizeof(name), text, sizeof(text)));
    TEST_ASSERT_EQUAL_STRING("h i", text);
}

void test_ack_round_trip() {
    uint8_t body[8];
    TEST_ASSERT_EQUAL_UINT32(8, packAck(0x11223344u, 0x55667788u, body));
    uint32_t s = 0, n = 0;
    TEST_ASSERT_TRUE(parseAck(body, 8, s, n));
    TEST_ASSERT_EQUAL_UINT32(0x11223344u, s);
    TEST_ASSERT_EQUAL_UINT32(0x55667788u, n);
    TEST_ASSERT_FALSE(parseAck(body, 7, s, n));
}

void test_dedup() {
    Dedup d;
    TEST_ASSERT_FALSE(d.seen(1, 100));
    TEST_ASSERT_TRUE(d.seen(1, 100));
    TEST_ASSERT_FALSE(d.seen(2, 100));  // another sender
    for (uint32_t i = 0; i < Dedup::kSize; ++i) d.seen(9, i);  // push the first ones out
    TEST_ASSERT_FALSE(d.seen(1, 100));
}

void test_channel_id_differs() {
    TEST_ASSERT_TRUE(channelId("field") != channelId("base"));
    TEST_ASSERT_EQUAL_UINT8(channelId("field"), channelId("field"));
}

void test_ping_pong_round_trip() {
    uint8_t b[16];
    TEST_ASSERT_EQUAL_UINT32(2, packPing(513, b));
    uint16_t seq = 0;
    TEST_ASSERT_TRUE(parsePing(b, 2, seq));
    TEST_ASSERT_EQUAL_UINT16(513, seq);
    TEST_ASSERT_FALSE(parsePing(b, 3, seq));
    PongInfo p;
    p.src = 0xCAFEBABEu;
    p.nonce = 0x01020304u;
    p.seq = 65535;
    p.rssi = -118;
    p.snr = -12;
    TEST_ASSERT_EQUAL_UINT32(12, packPong(p, b));
    PongInfo r;
    TEST_ASSERT_TRUE(parsePong(b, 12, r));
    TEST_ASSERT_EQUAL_UINT32(p.src, r.src);
    TEST_ASSERT_EQUAL_UINT32(p.nonce, r.nonce);
    TEST_ASSERT_EQUAL_UINT16(65535, r.seq);
    TEST_ASSERT_EQUAL_INT8(-118, r.rssi);
    TEST_ASSERT_EQUAL_INT8(-12, r.snr);
    TEST_ASSERT_FALSE(r.hasPos);
    TEST_ASSERT_FALSE(parsePong(b, 11, r));
}

void test_pong_with_position() {
    PongInfo p;
    p.src = 1;
    p.nonce = 2;
    p.seq = 3;
    p.rssi = -90;
    p.snr = 5;
    p.hasPos = true;
    p.latE7 = 451234567;    // 45.1234567 (an illustrative position)
    p.lonE7 = -1234567890;  // -123.4567890 (west, negative)
    uint8_t b[kMaxPong];
    TEST_ASSERT_EQUAL_UINT32(20, packPong(p, b));
    PongInfo r;
    TEST_ASSERT_TRUE(parsePong(b, 20, r));
    TEST_ASSERT_TRUE(r.hasPos);
    TEST_ASSERT_EQUAL_INT32(451234567, r.latE7);
    TEST_ASSERT_EQUAL_INT32(-1234567890, r.lonE7);
    TEST_ASSERT_EQUAL_INT8(-90, r.rssi);
    b[15] = 0x7F;  // latitude beyond 90 degrees: not a position
    TEST_ASSERT_FALSE(parsePong(b, 20, r));
    TEST_ASSERT_FALSE(parsePong(b, 16, r));
}

void test_beacon_round_trip() {
    BeaconInfo b;
    b.seq = 513;
    b.intervalS = 23;
    b.dbm = 14;
    b.sf = 9;
    strcpy(b.name, "Mantis-1");
    uint8_t buf[kMaxBeacon];
    size_t n = packBeacon(b, buf);
    TEST_ASSERT_EQUAL_UINT32(8 + 8, n);
    BeaconInfo r;
    TEST_ASSERT_TRUE(parseBeacon(buf, n, r));
    TEST_ASSERT_EQUAL_UINT16(513, r.seq);
    TEST_ASSERT_EQUAL_UINT16(23, r.intervalS);
    TEST_ASSERT_EQUAL_INT8(14, r.dbm);
    TEST_ASSERT_EQUAL_UINT8(9, r.sf);
    TEST_ASSERT_FALSE(r.hasPos);
    TEST_ASSERT_EQUAL_STRING("Mantis-1", r.name);

    b.hasPos = true;  // illustrative coordinates
    b.latE7 = 451234567;
    b.lonE7 = 91234567;
    b.name[0] = '\0';
    n = packBeacon(b, buf);
    TEST_ASSERT_EQUAL_UINT32(8 + 8, n);
    TEST_ASSERT_TRUE(parseBeacon(buf, n, r));
    TEST_ASSERT_TRUE(r.hasPos);
    TEST_ASSERT_EQUAL_INT32(451234567, r.latE7);
    TEST_ASSERT_EQUAL_INT32(91234567, r.lonE7);
    TEST_ASSERT_EQUAL_STRING("", r.name);

    TEST_ASSERT_FALSE(parseBeacon(buf, n - 1, r));  // cut short
    TEST_ASSERT_FALSE(parseBeacon(buf, 5, r));
    buf[7] = 0xFF;  // a latitude beyond 90 degrees
    buf[8] = 0xFF;
    buf[9] = 0xFF;
    buf[10] = 0x7F;
    TEST_ASSERT_FALSE(parseBeacon(buf, n, r));
    strcpy(b.name, "fifteen-chars-x");  // the longest name
    b.hasPos = false;
    n = packBeacon(b, buf);
    TEST_ASSERT_EQUAL_UINT32(8 + kMaxName, n);
    TEST_ASSERT_TRUE(parseBeacon(buf, n, r));
    TEST_ASSERT_EQUAL_UINT32(kMaxName, strlen(r.name));
    TEST_ASSERT_TRUE(kHeaderLen + kMaxBeacon + kTagLen <= 251);
}

void test_max_frame_fits_a_lora_packet() {
    TEST_ASSERT_TRUE(kMaxFrame <= 251);  // the link carries up to 251 bytes of a LoRa packet
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_header_round_trip);
    RUN_TEST(test_header_rejects_other_frames);
    RUN_TEST(test_iv_is_unique_per_sender_and_nonce);
    RUN_TEST(test_text_round_trip);
    RUN_TEST(test_text_limits);
    RUN_TEST(test_text_control_characters_are_blanked);
    RUN_TEST(test_ack_round_trip);
    RUN_TEST(test_dedup);
    RUN_TEST(test_channel_id_differs);
    RUN_TEST(test_ping_pong_round_trip);
    RUN_TEST(test_pong_with_position);
    RUN_TEST(test_beacon_round_trip);
    RUN_TEST(test_max_frame_fits_a_lora_packet);
    return UNITY_END();
}
