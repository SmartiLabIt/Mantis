// Host unit tests of the MeshCore packet reading (lib/MantisCore/src/mantis_meshcore):
// pio test -e native -f test_meshcore
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <string.h>
#include <unity.h>

#include "mantis_meshcore.h"

using namespace mantis::meshcore;

void setUp() {}
void tearDown() {}

// A group text on the public channel, built by an independent implementation (.NET AES-128-ECB, the MAC
// checked with Python's hmac): flood, no path; plaintext = timestamp 1798070400, flags 0,
// "Mantis: hello mesh", zero padding.
const uint8_t kGroupPkt[] = {0x15, 0x00, 0x11, 0xBD, 0x9C, 0x02, 0x24, 0xD7, 0x9E, 0xB9, 0xEE, 0x61, 0xF0,
                             0x31, 0xD7, 0x45, 0x7B, 0x2A, 0x13, 0xA1, 0x60, 0xC5, 0x99, 0x43, 0x5F, 0x47,
                             0x88, 0xC2, 0x69, 0xEB, 0x72, 0xC4, 0x72, 0x79, 0x85, 0x8F, 0xB4};

void test_presets() {
    TEST_ASSERT_TRUE(presetCount() >= 4);
    TEST_ASSERT_EQUAL_STRING("EU/UK Narrow", preset(0).name);
    TEST_ASSERT_EQUAL_UINT32(869618000u, preset(0).freqHz);
    TEST_ASSERT_EQUAL_UINT32(62500u, preset(0).bwHz);
    TEST_ASSERT_EQUAL_UINT8(8, preset(0).sf);
    for (int i = 0; i < presetCount(); ++i) {  // every preset fits the 869.4-869.65 MHz sub-band
        TEST_ASSERT_TRUE(preset(i).freqHz - preset(i).bwHz / 2 >= 869400000u);
        TEST_ASSERT_TRUE(preset(i).freqHz + preset(i).bwHz / 2 <= 869650000u);
    }
    TEST_ASSERT_EQUAL_STRING("EU/UK Narrow", preset(99).name);  // out of range: the default
}

void test_packet_group() {
    Packet p;
    TEST_ASSERT_TRUE(parsePacket(kGroupPkt, sizeof(kGroupPkt), p));
    TEST_ASSERT_EQUAL_UINT8(Flood, p.routeType());
    TEST_ASSERT_TRUE(p.flood());
    TEST_ASSERT_FALSE(p.transport());
    TEST_ASSERT_EQUAL_UINT8(GrpTxt, p.payloadType());
    TEST_ASSERT_EQUAL_UINT8(0, p.version());
    TEST_ASSERT_EQUAL_UINT8(0, p.hopCount);
    TEST_ASSERT_EQUAL_UINT32(35, p.payloadLen);
    GroupInfo g;
    TEST_ASSERT_TRUE(parseGroup(p.payload, p.payloadLen, g));
    TEST_ASSERT_EQUAL_UINT8(0x11, g.channelHash);  // the public channel
    TEST_ASSERT_EQUAL_UINT8(0xBD, g.mac[0]);
    TEST_ASSERT_EQUAL_UINT32(32, g.cipherLen);
    TEST_ASSERT_FALSE(parseGroup(p.payload, p.payloadLen - 1, g));  // not whole blocks
}

void test_packet_transport_and_path() {
    // Transport flood advert-type header, codes 0x1234 / 0xABCD, 2 hops with 2-byte hashes, 3-byte payload.
    const uint8_t pkt[] = {0x10, 0x34, 0x12, 0xCD, 0xAB, 0x42, 0xA1, 0xA2, 0xB1, 0xB2, 0x01, 0x02, 0x03};
    Packet p;
    TEST_ASSERT_TRUE(parsePacket(pkt, sizeof(pkt), p));
    TEST_ASSERT_TRUE(p.transport());
    TEST_ASSERT_TRUE(p.flood());
    TEST_ASSERT_EQUAL_UINT8(Advert, p.payloadType());
    TEST_ASSERT_EQUAL_UINT16(0x1234, p.transportCode[0]);
    TEST_ASSERT_EQUAL_UINT16(0xABCD, p.transportCode[1]);
    TEST_ASSERT_EQUAL_UINT8(2, p.hashSize);
    TEST_ASSERT_EQUAL_UINT8(2, p.hopCount);
    TEST_ASSERT_EQUAL_UINT32(4, p.pathBytes);
    TEST_ASSERT_EQUAL_UINT8(0xB1, p.path[2]);
    TEST_ASSERT_EQUAL_UINT32(3, p.payloadLen);
    TEST_ASSERT_EQUAL_UINT8(0x01, p.payload[0]);

    const uint8_t reserved[] = {0x11, 0xC1, 0xAA, 0x01};  // hash size code 3: reserved
    TEST_ASSERT_FALSE(parsePacket(reserved, sizeof(reserved), p));
    const uint8_t noPayload[] = {0x11, 0x02, 0xAA, 0xBB};  // the path eats the whole packet
    TEST_ASSERT_FALSE(parsePacket(noPayload, sizeof(noPayload), p));
    uint8_t longPath[80] = {0x11, 0x7F};  // 63 hops x 2 bytes = 126 > 64
    TEST_ASSERT_FALSE(parsePacket(longPath, sizeof(longPath), p));
}

void test_packet_id_ignores_path() {
    const uint8_t a[] = {0x11, 0x00, 0x55, 0x66, 0x77};
    const uint8_t b[] = {0x11, 0x02, 0x10, 0x20, 0x55, 0x66, 0x77};  // the same packet relayed twice
    const uint8_t c[] = {0x11, 0x00, 0x55, 0x66, 0x78};
    Packet pa, pb, pc;
    TEST_ASSERT_TRUE(parsePacket(a, sizeof(a), pa));
    TEST_ASSERT_TRUE(parsePacket(b, sizeof(b), pb));
    TEST_ASSERT_TRUE(parsePacket(c, sizeof(c), pc));
    TEST_ASSERT_EQUAL_UINT32(packetId(pa), packetId(pb));
    TEST_ASSERT_NOT_EQUAL(packetId(pa), packetId(pc));
}

void test_advert() {
    uint8_t ad[100 + 1 + 8 + 9];
    for (int i = 0; i < 32; ++i) ad[i] = static_cast<uint8_t>(i + 1);  // public key
    const uint32_t ts = 1798070400u;
    memcpy(ad + 32, &ts, 4);
    memset(ad + 36, 0xEE, 64);  // signature (not checked here)
    ad[100] = 0x92;             // has name, has location, repeater
    const int32_t lat = 45123456, lon = 9123456;  // illustrative
    memcpy(ad + 101, &lat, 4);
    memcpy(ad + 105, &lon, 4);
    memcpy(ad + 109, "Rpt North", 9);
    AdvertInfo a;
    TEST_ASSERT_TRUE(parseAdvert(ad, sizeof(ad), a));
    TEST_ASSERT_EQUAL_UINT8(1, a.pubKey[0]);
    TEST_ASSERT_EQUAL_UINT32(ts, a.timestamp);
    TEST_ASSERT_EQUAL_UINT8(TypeRepeater, a.type);
    TEST_ASSERT_TRUE(a.hasLocation);
    TEST_ASSERT_EQUAL_INT32(lat, a.latE6);
    TEST_ASSERT_EQUAL_INT32(lon, a.lonE6);
    TEST_ASSERT_EQUAL_STRING("Rpt North", a.name);
    TEST_ASSERT_EQUAL_STRING("repeater", nodeTypeName(a.type));

    TEST_ASSERT_TRUE(parseAdvert(ad, 100, a));  // no app data
    TEST_ASSERT_EQUAL_UINT8(TypeNone, a.type);
    TEST_ASSERT_EQUAL_STRING("", a.name);
    TEST_ASSERT_FALSE(parseAdvert(ad, 105, a));  // location flagged but cut short
    TEST_ASSERT_FALSE(parseAdvert(ad, 99, a));

    ad[100] = 0x81;  // a chat node with a name only
    memcpy(ad + 101, "Base\x01", 5);
    TEST_ASSERT_TRUE(parseAdvert(ad, 106, a));
    TEST_ASSERT_EQUAL_UINT8(TypeChat, a.type);
    TEST_ASSERT_FALSE(a.hasLocation);
    TEST_ASSERT_EQUAL_STRING("Base ", a.name);  // a control character becomes a space
}

void test_text_and_sender() {
    const uint8_t plain[32] = {0x80, 0x60, 0x2c, 0x6b, 0x00, 'M', 'a', 'n', 't', 'i', 's', ':', ' ',
                               'h',  'e',  'l',  'l',  'o',  ' ', 'm', 'e', 's', 'h'};
    TextInfo t;
    TEST_ASSERT_TRUE(parseText(plain, sizeof(plain), t));
    TEST_ASSERT_EQUAL_UINT32(1798070400u, t.timestamp);
    TEST_ASSERT_EQUAL_UINT8(0, t.txtType);
    TEST_ASSERT_EQUAL_UINT8(0, t.attempt);
    TEST_ASSERT_EQUAL_UINT32(18, t.textLen);
    char name[33];
    const char* body;
    size_t bodyLen;
    TEST_ASSERT_TRUE(splitSender(t.text, t.textLen, name, sizeof(name), body, bodyLen));
    TEST_ASSERT_EQUAL_STRING("Mantis", name);
    TEST_ASSERT_EQUAL_UINT32(10, bodyLen);
    TEST_ASSERT_EQUAL_MEMORY("hello mesh", body, 10);
    TEST_ASSERT_FALSE(splitSender("no sender here", 14, name, sizeof(name), body, bodyLen));
    TEST_ASSERT_EQUAL_UINT32(14, bodyLen);
    const uint8_t typed[6] = {0, 0, 0, 0, 0x09, 'x'};  // txt type 2 (signed), attempt 1
    TEST_ASSERT_TRUE(parseText(typed, sizeof(typed), t));
    TEST_ASSERT_EQUAL_UINT8(2, t.txtType);
    TEST_ASSERT_EQUAL_UINT8(1, t.attempt);
    TEST_ASSERT_FALSE(parseText(typed, 4, t));
}

void test_keys() {
    uint8_t k[32], pub[16];
    publicKey(pub);
    TEST_ASSERT_EQUAL_UINT32(16, decodeKey("izOH6cXN6mrJ5e26oRXNcg==", k));  // as the MeshCore app writes it
    TEST_ASSERT_EQUAL_UINT8_ARRAY(pub, k, 16);
    TEST_ASSERT_EQUAL_UINT32(16, decodeKey("8b3387e9c5cdea6ac9e5edbaa115cd72", k));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(pub, k, 16);
    TEST_ASSERT_EQUAL_UINT32(32, decodeKey("AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8=", k));
    TEST_ASSERT_EQUAL_UINT8(31, k[31]);
    TEST_ASSERT_EQUAL_UINT32(0, decodeKey("not a key", k));
    TEST_ASSERT_EQUAL_UINT32(0, decodeKey("izOH6cXN6mrJ5e26", k));  // 12 bytes
    TEST_ASSERT_EQUAL_UINT32(0, decodeKey("", k));
}

void test_other_payloads() {
    uint8_t d[2 + 2 + 16] = {0xA1, 0x3F};
    AddressedInfo ad;
    TEST_ASSERT_TRUE(parseAddressed(d, sizeof(d), ad));
    TEST_ASSERT_EQUAL_UINT8(0xA1, ad.dest);
    TEST_ASSERT_EQUAL_UINT8(0x3F, ad.src);
    TEST_ASSERT_EQUAL_UINT32(16, ad.cipherLen);
    TEST_ASSERT_FALSE(parseAddressed(d, sizeof(d) - 1, ad));

    uint8_t an[1 + 32 + 2 + 16] = {0x7C, 0x55};
    AnonInfo ai;
    TEST_ASSERT_TRUE(parseAnon(an, sizeof(an), ai));
    TEST_ASSERT_EQUAL_UINT8(0x7C, ai.dest);
    TEST_ASSERT_EQUAL_UINT8(0x55, ai.pubKey[0]);

    uint8_t tr[9 + 3] = {0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, 0x00, 0xA1, 0xB2, 0xC3};
    TraceInfo ti;
    TEST_ASSERT_TRUE(parseTrace(tr, sizeof(tr), ti));
    TEST_ASSERT_EQUAL_UINT32(0x12345678u, ti.tag);
    TEST_ASSERT_EQUAL_UINT8(1, ti.hashSize);
    TEST_ASSERT_EQUAL_UINT8(3, ti.hops);
    tr[8] = 0x01;  // 2-byte hashes
    TEST_ASSERT_TRUE(parseTrace(tr, sizeof(tr), ti));
    TEST_ASSERT_EQUAL_UINT8(2, ti.hashSize);
    TEST_ASSERT_EQUAL_UINT8(1, ti.hops);

    uint8_t dr[6 + 8] = {0x92, 0x14, 1, 2, 3, 4, 0xAB};  // discover response from a repeater, SNR 5 dB
    ControlInfo ci;
    TEST_ASSERT_TRUE(parseControl(dr, sizeof(dr), ci));
    TEST_ASSERT_EQUAL_UINT8(0x9, ci.subType);
    TEST_ASSERT_EQUAL_UINT8(TypeRepeater, ci.nodeType);
    TEST_ASSERT_EQUAL_INT8(20, ci.snrX4);
    TEST_ASSERT_EQUAL_UINT32(8, ci.keyLen);
    TEST_ASSERT_EQUAL_UINT8(0xAB, ci.key[0]);
    const uint8_t req[] = {0x81, 0x02};  // discover request
    TEST_ASSERT_TRUE(parseControl(req, sizeof(req), ci));
    TEST_ASSERT_EQUAL_UINT8(0x8, ci.subType);
}

void test_names() {
    TEST_ASSERT_EQUAL_STRING("advert", payloadTypeName(Advert));
    TEST_ASSERT_EQUAL_STRING("group text", payloadTypeName(GrpTxt));
    TEST_ASSERT_EQUAL_STRING("reserved", payloadTypeName(0x0C));
    TEST_ASSERT_EQUAL_STRING("flood", routeTypeName(Flood));
    TEST_ASSERT_EQUAL_STRING("direct", routeTypeName(Direct));
    TEST_ASSERT_EQUAL_STRING("room", nodeTypeName(TypeRoom));
    TEST_ASSERT_EQUAL_STRING("", nodeTypeName(9));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_presets);
    RUN_TEST(test_packet_group);
    RUN_TEST(test_packet_transport_and_path);
    RUN_TEST(test_packet_id_ignores_path);
    RUN_TEST(test_advert);
    RUN_TEST(test_text_and_sender);
    RUN_TEST(test_keys);
    RUN_TEST(test_other_payloads);
    RUN_TEST(test_names);
    return UNITY_END();
}
