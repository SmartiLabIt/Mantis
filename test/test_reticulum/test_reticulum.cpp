// Host unit tests of the Reticulum / RNode reading (lib/MantisCore/src/mantis_reticulum):
// pio test -e native -f test_reticulum
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <string.h>
#include <unity.h>

#include "mantis_reticulum.h"

using namespace mantis::reticulum;

void setUp() {}
void tearDown() {}

// An announce made by Reticulum 1.6.2 itself (Destination.announce(send=False)) for an lxmf.delivery
// destination of a test identity (bytes 0..63 as its private keys), app data = msgpack ["Mantis Test", nil]
// followed by the stamp extension Reticulum 1.6 appends. Destination fae321c4..., identity aca31af0....
const uint8_t kAnnounce[] = {
    0x01, 0x00, 0xFA, 0xE3, 0x21, 0xC4, 0x42, 0xE3, 0xC9, 0xBD, 0xCD, 0x7A, 0x3E, 0x79, 0xD8, 0x50, 0xE0, 0x3C,
    0x00, 0x8F, 0x40, 0xC5, 0xAD, 0xB6, 0x8F, 0x25, 0x62, 0x4A, 0xE5, 0xB2, 0x14, 0xEA, 0x76, 0x7A, 0x6E, 0xC9,
    0x4D, 0x82, 0x9D, 0x3D, 0x7B, 0x5E, 0x1A, 0xD1, 0xBA, 0x6F, 0x3E, 0x21, 0x38, 0x28, 0x5F, 0x29, 0xAC, 0xBA,
    0xE1, 0x41, 0xBC, 0xCA, 0xF0, 0xB2, 0x2E, 0x1A, 0x94, 0xD3, 0x4D, 0x0B, 0xC7, 0x36, 0x1E, 0x52, 0x6D, 0x0B,
    0xFE, 0x12, 0xC8, 0x97, 0x94, 0xBC, 0x93, 0x22, 0x96, 0x6D, 0xD7, 0x6E, 0xC6, 0x0B, 0xC3, 0x18, 0xE2, 0xC0,
    0xF0, 0xD9, 0x08, 0x1D, 0x70, 0x78, 0x83, 0xEF, 0x00, 0x6B, 0x2B, 0x61, 0x75, 0xD0, 0x2A, 0x40, 0x9F, 0xE4,
    0x1C, 0xBF, 0x47, 0x56, 0x12, 0xDE, 0xB3, 0xB0, 0x44, 0x70, 0x4C, 0xBD, 0xFA, 0xC3, 0xA8, 0x39, 0x04, 0xEF,
    0xEA, 0xD1, 0x9A, 0x48, 0x4D, 0xA7, 0x48, 0x74, 0xAC, 0xEE, 0x7C, 0xD8, 0x21, 0xA7, 0x50, 0x5D, 0x72, 0x1D,
    0xEA, 0x24, 0x10, 0x80, 0x8B, 0xB5, 0x6E, 0x2E, 0x61, 0xAD, 0x09, 0x60, 0x86, 0x9D, 0x59, 0x03, 0x74, 0x88,
    0xA0, 0x1D, 0xD1, 0x8E, 0x0C, 0x92, 0xC4, 0x0B, 0x4D, 0x61, 0x6E, 0x74, 0x69, 0x73, 0x20, 0x54, 0x65, 0x73,
    0x74, 0xC0, 0xC1, 0x00, 0x60, 0x06, 0x6E, 0x3A, 0x33, 0x64, 0xB8, 0x3E, 0x2B, 0xAA, 0xAA, 0xD9, 0x9F, 0x07,
    0x80, 0x0C};

void test_kiss_encode() {
    const uint8_t data[] = {0x01, kFend, 0x02, kFesc, 0x03};
    uint8_t out[32];
    const size_t n = kissEncode(CmdData, data, sizeof(data), out, sizeof(out));
    const uint8_t want[] = {kFend, 0x00, 0x01, kFesc, kTfend, 0x02, kFesc, kTfesc, 0x03, kFend};
    TEST_ASSERT_EQUAL_UINT32(sizeof(want), n);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, out, n);
    TEST_ASSERT_EQUAL_UINT32(0, kissEncode(CmdData, data, sizeof(data), out, 5));  // does not fit
}

void test_kiss_decode_detect() {
    // What Reticulum sends to find an RNode: detect, firmware version, platform, MCU in one burst.
    const uint8_t burst[] = {kFend, CmdDetect, kDetectReq, kFend, CmdFwVersion, 0x00, kFend,
                             CmdPlatform, 0x00, kFend, CmdMcu, 0x00, kFend};
    KissDecoder d;
    uint8_t cmds[4];
    int n = 0;
    for (uint8_t b : burst) {
        if (d.feed(b)) {
            TEST_ASSERT_EQUAL_UINT32(1, d.length());
            if (n < 4) cmds[n] = d.command();
            ++n;
        }
    }
    TEST_ASSERT_EQUAL_INT(4, n);
    TEST_ASSERT_EQUAL_UINT8(CmdDetect, cmds[0]);
    TEST_ASSERT_EQUAL_UINT8(CmdFwVersion, cmds[1]);
    TEST_ASSERT_EQUAL_UINT8(CmdPlatform, cmds[2]);
    TEST_ASSERT_EQUAL_UINT8(CmdMcu, cmds[3]);
}

void test_kiss_roundtrip_and_outside() {
    uint8_t data[300];
    for (size_t i = 0; i < sizeof(data); ++i) data[i] = static_cast<uint8_t>(i * 7);
    data[3] = kFend;
    data[4] = kFesc;
    uint8_t enc[700];
    const size_t n = kissEncode(CmdData, data, sizeof(data), enc, sizeof(enc));
    TEST_ASSERT_TRUE(n > sizeof(data));
    KissDecoder d;
    TEST_ASSERT_FALSE(d.feed('x'));  // text before any frame is outside
    TEST_ASSERT_TRUE(d.outside());
    bool done = false;
    for (size_t i = 0; i < n; ++i) done = d.feed(enc[i]);
    TEST_ASSERT_TRUE(done);
    TEST_ASSERT_EQUAL_UINT8(CmdData, d.command());
    TEST_ASSERT_EQUAL_UINT32(sizeof(data), d.length());
    TEST_ASSERT_EQUAL_UINT8_ARRAY(data, d.data(), sizeof(data));
    // Two FENDs in a row (an empty frame) give nothing.
    TEST_ASSERT_FALSE(d.feed(kFend));
}

void test_kiss_two_byte_values() {
    // A 4-byte value (big endian, like a frequency) with bytes that need escaping.
    const uint8_t f[] = {0x33, 0xC0, 0xDB, 0x00};
    uint8_t enc[16];
    const size_t n = kissEncode(CmdFrequency, f, 4, enc, sizeof(enc));
    KissDecoder d;
    bool done = false;
    for (size_t i = 0; i < n; ++i) done = d.feed(enc[i]);
    TEST_ASSERT_TRUE(done);
    TEST_ASSERT_EQUAL_UINT32(4, d.length());
    TEST_ASSERT_EQUAL_HEX32(0x33C0DB00u, be32(d.data()));
}

void test_radio_settings() {
    TEST_ASSERT_EQUAL_HEX8(0x04, sx126xBwCode(125000));
    TEST_ASSERT_EQUAL_HEX8(0x03, sx126xBwCode(62500));
    TEST_ASSERT_EQUAL_HEX8(0x0A, sx126xBwCode(41700));
    TEST_ASSERT_EQUAL_HEX8(0x04, sx126xBwCode(100000));  // rounded up, as the RNode does
    TEST_ASSERT_EQUAL_HEX8(0x06, sx126xBwCode(300000));
    TEST_ASSERT_EQUAL_UINT32(10400, sx126xBwHz(0x08));
    TEST_ASSERT_EQUAL_UINT32(500000, sx126xBwHz(0x06));
    TEST_ASSERT_EQUAL_UINT32(3125, bitrate(8, 125000, 5));
    TEST_ASSERT_EQUAL_UINT32(5468, bitrate(7, 125000, 5));
    // 24 ms of preamble, at least 18 symbols; 6 ms above 30 kbit/s.
    TEST_ASSERT_EQUAL_UINT16(24, preambleSymbols(7, 125000, 5));
    TEST_ASSERT_EQUAL_UINT16(18, preambleSymbols(8, 125000, 5));
    TEST_ASSERT_EQUAL_UINT16(18, preambleSymbols(12, 125000, 8));
    TEST_ASSERT_EQUAL_UINT16(94, preambleSymbols(5, 500000, 5));   // fast: 6 ms / 64 us
    TEST_ASSERT_EQUAL_UINT16(188, preambleSymbols(6, 500000, 8));  // 23 kbit/s: 24 ms / 128 us
    // Low data rate: above 16 ms in whole milliseconds (16.384 ms is not).
    TEST_ASSERT_FALSE(lowDataRate(11, 125000));
    TEST_ASSERT_TRUE(lowDataRate(12, 125000));
    TEST_ASSERT_TRUE(lowDataRate(11, 62500));
    TEST_ASSERT_FALSE(lowDataRate(10, 125000));
}

void test_split_and_reassemble() {
    TEST_ASSERT_FALSE(split(254));
    TEST_ASSERT_TRUE(split(255));
    TEST_ASSERT_EQUAL_UINT32(254, partLen(254, 0));
    TEST_ASSERT_EQUAL_UINT32(0, partLen(254, 1));
    TEST_ASSERT_EQUAL_UINT32(254, partLen(500, 0));
    TEST_ASSERT_EQUAL_UINT32(246, partLen(500, 1));
    TEST_ASSERT_EQUAL_UINT32(254, partStart(1));

    uint8_t pkt[500];
    for (size_t i = 0; i < sizeof(pkt); ++i) pkt[i] = static_cast<uint8_t>(i);
    const uint8_t header = 0x50 | kFlagSplit;
    uint8_t f0[255], f1[255];
    f0[0] = header;
    memcpy(f0 + 1, pkt, partLen(500, 0));
    f1[0] = header;
    memcpy(f1 + 1, pkt + partStart(1), partLen(500, 1));

    Reassembler r;
    TEST_ASSERT_FALSE(r.feed(f0, 1 + partLen(500, 0)));
    TEST_ASSERT_TRUE(r.feed(f1, 1 + partLen(500, 1)));
    TEST_ASSERT_EQUAL_UINT32(500, r.length());
    TEST_ASSERT_EQUAL_UINT8_ARRAY(pkt, r.packet(), 500);

    // A whole packet between the halves drops the first half; a first half with another sequence restarts.
    const uint8_t whole[] = {0x30, 0xAA, 0xBB};
    TEST_ASSERT_FALSE(r.feed(f0, 255));
    TEST_ASSERT_TRUE(r.feed(whole, sizeof(whole)));
    TEST_ASSERT_EQUAL_UINT32(2, r.length());
    TEST_ASSERT_FALSE(r.feed(f1, 1 + partLen(500, 1)));  // a lone second half is taken as a first half
    f0[0] = 0x70 | kFlagSplit;
    TEST_ASSERT_FALSE(r.feed(f0, 255));
    TEST_ASSERT_FALSE(r.feed(f1, 1 + partLen(500, 1)));  // other sequence: not ours
}

void test_packet_header() {
    Packet p;
    TEST_ASSERT_TRUE(parsePacket(kAnnounce, sizeof(kAnnounce), p));
    TEST_ASSERT_EQUAL_UINT8(Announce, p.packetType());
    TEST_ASSERT_EQUAL_UINT8(Single, p.destType());
    TEST_ASSERT_EQUAL_UINT8(0, p.headerType());
    TEST_ASSERT_FALSE(p.contextFlag());
    TEST_ASSERT_EQUAL_UINT8(0, p.hops);
    TEST_ASSERT_NULL(p.transportId);
    TEST_ASSERT_EQUAL_UINT8(0xFA, p.destination[0]);
    TEST_ASSERT_EQUAL_UINT8(0x3C, p.destination[15]);
    TEST_ASSERT_EQUAL_UINT32(sizeof(kAnnounce) - 19, p.dataLen);

    // Header 2 (through a transport node): the transport id comes first.
    uint8_t h2[2 + 32 + 1 + 3] = {0x51, 0x02};  // header 2, transport, single, announce; 2 hops
    for (int i = 0; i < 16; ++i) h2[2 + i] = 0x10 + i;
    for (int i = 0; i < 16; ++i) h2[18 + i] = 0x40 + i;
    h2[34] = 0x00;
    TEST_ASSERT_TRUE(parsePacket(h2, sizeof(h2), p));
    TEST_ASSERT_EQUAL_UINT8(1, p.headerType());
    TEST_ASSERT_EQUAL_UINT8(1, p.transportType());
    TEST_ASSERT_EQUAL_UINT8(2, p.hops);
    TEST_ASSERT_EQUAL_UINT8(0x10, p.transportId[0]);
    TEST_ASSERT_EQUAL_UINT8(0x40, p.destination[0]);
    TEST_ASSERT_EQUAL_UINT32(3, p.dataLen);

    // Masked with an access code: only the flags.
    const uint8_t ifac[] = {0x81, 0x00, 1, 2, 3};
    TEST_ASSERT_FALSE(parsePacket(ifac, sizeof(ifac), p));
    TEST_ASSERT_TRUE(p.ifac());
    TEST_ASSERT_FALSE(parsePacket(kAnnounce, 10, p));  // too short
}

void test_announce() {
    Packet p;
    AnnounceInfo a;
    TEST_ASSERT_TRUE(parsePacket(kAnnounce, sizeof(kAnnounce), p));
    TEST_ASSERT_TRUE(parseAnnounce(p, a));
    TEST_ASSERT_EQUAL_UINT8(0x8F, a.publicKey[0]);
    TEST_ASSERT_NULL(a.ratchet);
    const uint8_t lxmf[10] = {0x6E, 0xC6, 0x0B, 0xC3, 0x18, 0xE2, 0xC0, 0xF0, 0xD9, 0x08};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(lxmf, a.nameHash, 10);
    TEST_ASSERT_EQUAL_STRING("LXMF", appName(a.nameHash));
    TEST_ASSERT_EQUAL_UINT32(15 + kStampExtLen, a.appDataLen);
    TEST_ASSERT_TRUE(hasStamp(a.appData, a.appDataLen));
    char name[32];
    TEST_ASSERT_TRUE(displayName(a.appData, a.appDataLen, name, sizeof(name)));
    TEST_ASSERT_EQUAL_STRING("Mantis Test", name);
    TEST_ASSERT_TRUE(displayName(a.appData, a.appDataLen, name, 7));  // cut to fit
    TEST_ASSERT_EQUAL_STRING("Mantis", name);

    // What the signature covers: destination, key, name hash, random hash, app data (stamp included).
    uint8_t sd[300];
    const size_t n = signedData(p, a, sd, sizeof(sd));
    TEST_ASSERT_EQUAL_UINT32(16 + 64 + 10 + 10 + a.appDataLen, n);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(p.destination, sd, 16);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(a.publicKey, sd + 16, 64);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(a.appData, sd + 100, a.appDataLen);
    TEST_ASSERT_EQUAL_UINT32(0, signedData(p, a, sd, 50));

    // With the context flag a 32-byte ratchet sits before the signature.
    uint8_t r[sizeof(kAnnounce) + 32];
    memcpy(r, kAnnounce, 19 + 84);
    memset(r + 19 + 84, 0x77, 32);
    memcpy(r + 19 + 84 + 32, kAnnounce + 19 + 84, sizeof(kAnnounce) - 19 - 84);
    r[0] |= 0x20;
    TEST_ASSERT_TRUE(parsePacket(r, sizeof(r), p));
    TEST_ASSERT_TRUE(parseAnnounce(p, a));
    TEST_ASSERT_NOT_NULL(a.ratchet);
    TEST_ASSERT_EQUAL_UINT8(0x77, a.ratchet[0]);
    TEST_ASSERT_EQUAL_UINT32(15 + kStampExtLen, a.appDataLen);
    TEST_ASSERT_EQUAL_UINT32(16 + 64 + 10 + 10 + 32 + a.appDataLen, signedData(p, a, sd, sizeof(sd)));

    // A data packet is not an announce; a short announce is refused.
    Packet q;
    const uint8_t data[] = {0x00, 0x00, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 0x00, 0xAB};
    TEST_ASSERT_TRUE(parsePacket(data, sizeof(data), q));
    TEST_ASSERT_FALSE(parseAnnounce(q, a));
    TEST_ASSERT_TRUE(parsePacket(kAnnounce, 19 + 100, q));
    TEST_ASSERT_FALSE(parseAnnounce(q, a));
}

void test_display_name_forms() {
    char name[24];
    const uint8_t plain[] = {'N', 'o', 'd', 'e', ' ', '1'};  // older nodes: the name as text
    TEST_ASSERT_TRUE(displayName(plain, sizeof(plain), name, sizeof(name)));
    TEST_ASSERT_EQUAL_STRING("Node 1", name);
    const uint8_t str8[] = {0x92, 0xD9, 0x03, 'a', 'b', 'c', 0x00};  // str 8
    TEST_ASSERT_TRUE(displayName(str8, sizeof(str8), name, sizeof(name)));
    TEST_ASSERT_EQUAL_STRING("abc", name);
    const uint8_t fixstr[] = {0x91, 0xA2, 'h', 'i'};
    TEST_ASSERT_TRUE(displayName(fixstr, sizeof(fixstr), name, sizeof(name)));
    TEST_ASSERT_EQUAL_STRING("hi", name);
    const uint8_t nil[] = {0x92, 0xC0, 0x00};  // no name
    TEST_ASSERT_FALSE(displayName(nil, sizeof(nil), name, sizeof(name)));
    const uint8_t propagation[] = {0x93, 0xC2, 0xCE, 0x00, 0x00, 0x00, 0x01, 0x01};  // [false, ...]: no name
    TEST_ASSERT_FALSE(displayName(propagation, sizeof(propagation), name, sizeof(name)));
    const uint8_t binary[] = {0x01, 0x02, 0x03};
    TEST_ASSERT_FALSE(displayName(binary, sizeof(binary), name, sizeof(name)));
    const uint8_t cut[] = {0x91, 0xA5, 'a', 'b'};  // shorter than it says
    TEST_ASSERT_FALSE(displayName(cut, sizeof(cut), name, sizeof(name)));
}

void test_names() {
    const uint8_t nomad[10] = {0x21, 0x3E, 0x63, 0x11, 0xBC, 0xEC, 0x54, 0xAB, 0x4F, 0xDE};
    TEST_ASSERT_EQUAL_STRING("NomadNet node", appName(nomad));
    const uint8_t unknown[10] = {0};
    TEST_ASSERT_EQUAL_STRING("", appName(unknown));
    TEST_ASSERT_EQUAL_STRING("announce", packetTypeName(Announce));
    TEST_ASSERT_EQUAL_STRING("link request", packetTypeName(LinkRequest));
    TEST_ASSERT_EQUAL_STRING("proof", packetTypeName(Proof));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_kiss_encode);
    RUN_TEST(test_kiss_decode_detect);
    RUN_TEST(test_kiss_roundtrip_and_outside);
    RUN_TEST(test_kiss_two_byte_values);
    RUN_TEST(test_radio_settings);
    RUN_TEST(test_split_and_reassemble);
    RUN_TEST(test_packet_header);
    RUN_TEST(test_announce);
    RUN_TEST(test_display_name_forms);
    RUN_TEST(test_names);
    return UNITY_END();
}
