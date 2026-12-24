// Host unit tests of the WPA handshake / PMKID parsing and hashcat 22000 export
// (lib/MantisCore/src/mantis_eapol): pio test -e native
//
// Real handshakes are reproduced byte by byte here, so the parsing and the hc22000 format are
// checked without a radio.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>
#include <string>

#include "mantis_eapol.h"

using mantis::eapol::Handshakes;
using mantis::eapol::KeyFrame;
using mantis::eapol::parseKey;

namespace {

const uint8_t kAp[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
const uint8_t kSta[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x02};

constexpr int kMic = 81;

// Build an EAPOL-Key frame. keyInfo chooses the message; nonce, mic and key data are filled in.
// Returns the length.
uint16_t makeKey(uint8_t* f, uint16_t keyInfo, const uint8_t* nonce, const uint8_t* mic,
                 const uint8_t* keyData, uint16_t keyDataLen) {
    const uint16_t frameLen = static_cast<uint16_t>(99 + keyDataLen);
    memset(f, 0, frameLen);
    f[0] = 2;                                      // 802.1X version
    f[1] = 3;                                      // type: EAPOL-Key
    f[2] = static_cast<uint8_t>((frameLen - 4) >> 8);
    f[3] = static_cast<uint8_t>((frameLen - 4) & 0xFF);
    f[4] = 2;                                      // RSN key descriptor
    f[5] = static_cast<uint8_t>(keyInfo >> 8);
    f[6] = static_cast<uint8_t>(keyInfo & 0xFF);
    f[16] = 1;                                     // replay counter = 1
    if (nonce) memcpy(f + 17, nonce, 32);
    if (mic) memcpy(f + kMic, mic, 16);
    f[97] = static_cast<uint8_t>(keyDataLen >> 8);
    f[98] = static_cast<uint8_t>(keyDataLen & 0xFF);
    if (keyData && keyDataLen) memcpy(f + 99, keyData, keyDataLen);
    return frameLen;
}

uint16_t makeM1(uint8_t* f, const uint8_t* anonce, const uint8_t* pmkid) {
    uint8_t kd[22] = {0xDD, 0x14, 0x00, 0x0F, 0xAC, 0x04};  // RSN PMKID KDE
    if (pmkid) memcpy(kd + 6, pmkid, 16);
    return makeKey(f, 0x008A, anonce, nullptr, pmkid ? kd : nullptr, pmkid ? 22 : 0);
}

uint16_t makeM2(uint8_t* f, const uint8_t* snonce, const uint8_t* mic) {
    uint8_t kd[22] = {0x30, 0x14};  // a plausible RSN information element
    return makeKey(f, 0x010A, snonce, mic, kd, 22);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_parse_m1_with_pmkid() {
    uint8_t anonce[32], pmkid[16];
    memset(anonce, 0x11, sizeof(anonce));
    memset(pmkid, 0x44, sizeof(pmkid));
    uint8_t f[160];
    const uint16_t n = makeM1(f, anonce, pmkid);
    const KeyFrame kf = parseKey(f, n);
    TEST_ASSERT_TRUE(kf.valid);
    TEST_ASSERT_EQUAL(1, kf.message);
    TEST_ASSERT_EQUAL(2, kf.keyVersion);
    TEST_ASSERT_TRUE(kf.hasNonce);
    TEST_ASSERT_TRUE(kf.hasPmkid);
    TEST_ASSERT_FALSE(kf.hasMic);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(pmkid, kf.pmkid, 16);
}

void test_parse_m2_has_mic() {
    uint8_t snonce[32], mic[16];
    memset(snonce, 0x22, sizeof(snonce));
    memset(mic, 0x33, sizeof(mic));
    uint8_t f[160];
    const uint16_t n = makeM2(f, snonce, mic);
    const KeyFrame kf = parseKey(f, n);
    TEST_ASSERT_TRUE(kf.valid);
    TEST_ASSERT_EQUAL(2, kf.message);
    TEST_ASSERT_TRUE(kf.hasMic);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(mic, kf.mic, 16);
}

void test_group_rekey_is_ignored() {
    uint8_t f[160];
    uint8_t nonce[32] = {};
    uint8_t mic[16] = {};
    // ack + mic + secure but no pairwise bit: a group-key frame, not the 4-way handshake.
    makeKey(f, 0x0382, nonce, mic, nullptr, 0);
    const KeyFrame kf = parseKey(f, 99);
    TEST_ASSERT_EQUAL(0, kf.message);
    TEST_ASSERT_FALSE(kf.valid);
}

void test_full_handshake_exports_two_lines() {
    uint8_t anonce[32], snonce[32], mic[16], pmkid[16];
    memset(anonce, 0x11, sizeof(anonce));
    memset(snonce, 0x22, sizeof(snonce));
    memset(mic, 0x33, sizeof(mic));
    memset(pmkid, 0x44, sizeof(pmkid));
    uint8_t m1[160], m2[160];
    const uint16_t n1 = makeM1(m1, anonce, pmkid);
    const uint16_t n2 = makeM2(m2, snonce, mic);

    Handshakes hs;
    hs.add(kAp, kSta, "HomeNet", 6, parseKey(m1, n1), m1, n1);
    hs.add(kAp, kSta, "HomeNet", 6, parseKey(m2, n2), m2, n2);
    TEST_ASSERT_EQUAL(1, hs.count());
    TEST_ASSERT_EQUAL(1, hs.crackableCount());

    // The stored M2 frame must have its MIC field zeroed.
    const Handshakes::Record& r = hs.at(0);
    for (int i = 0; i < 16; ++i) TEST_ASSERT_EQUAL_UINT8(0, r.eapol[kMic + i]);

    char buf[1024];
    const int lines = Handshakes::toHc22000(r, buf, sizeof(buf));
    TEST_ASSERT_EQUAL(2, lines);
    const std::string out(buf);
    TEST_ASSERT_TRUE(out.find("WPA*01*") != std::string::npos);
    TEST_ASSERT_TRUE(out.find("WPA*02*") != std::string::npos);
    TEST_ASSERT_TRUE(out.find("486f6d654e6574") != std::string::npos);    // "HomeNet" in hex
    TEST_ASSERT_TRUE(out.find("*020000000001*") != std::string::npos);    // the access point MAC
    TEST_ASSERT_TRUE(out.find("44444444444444444444444444444444") != std::string::npos);  // PMKID
}

void test_pmkid_only_is_crackable() {
    uint8_t anonce[32], pmkid[16];
    memset(anonce, 0x11, sizeof(anonce));
    memset(pmkid, 0x44, sizeof(pmkid));
    uint8_t m1[160];
    const uint16_t n1 = makeM1(m1, anonce, pmkid);

    Handshakes hs;
    hs.add(kAp, kSta, "HomeNet", 6, parseKey(m1, n1), m1, n1);
    TEST_ASSERT_EQUAL(1, hs.crackableCount());
    char buf[512];
    TEST_ASSERT_EQUAL(1, Handshakes::toHc22000(hs.at(0), buf, sizeof(buf)));
    TEST_ASSERT_EQUAL('W', buf[0]);
    TEST_ASSERT_TRUE(std::string(buf).rfind("WPA*01*", 0) == 0);
}

void test_unknown_essid_is_not_exported() {
    uint8_t anonce[32], pmkid[16];
    memset(anonce, 0x11, sizeof(anonce));
    memset(pmkid, 0x44, sizeof(pmkid));
    uint8_t m1[160];
    const uint16_t n1 = makeM1(m1, anonce, pmkid);

    Handshakes hs;
    hs.add(kAp, kSta, "", 6, parseKey(m1, n1), m1, n1);  // ESSID not resolved
    TEST_ASSERT_EQUAL(0, hs.crackableCount());
    char buf[512];
    TEST_ASSERT_EQUAL(0, Handshakes::toHc22000(hs.at(0), buf, sizeof(buf)));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_parse_m1_with_pmkid);
    RUN_TEST(test_parse_m2_has_mic);
    RUN_TEST(test_group_rekey_is_ignored);
    RUN_TEST(test_full_handshake_exports_two_lines);
    RUN_TEST(test_pmkid_only_is_crackable);
    RUN_TEST(test_unknown_essid_is_not_exported);
    return UNITY_END();
}
