// Host unit tests of the inter-board link framing (lib/MantisCore/src/mantis_link):
// pio test -e native -f test_link
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_link.h"

using namespace mantis::link;

void setUp() {}
void tearDown() {}

// Feed a whole buffer; return how many valid frames the parser reported.
static int feedAll(Parser& p, const uint8_t* buf, size_t n, uint8_t* lastType = nullptr) {
    int frames = 0;
    for (size_t i = 0; i < n; ++i) {
        if (p.feed(buf[i])) {
            ++frames;
            if (lastType) *lastType = p.type();
        }
    }
    return frames;
}

void test_encode_shape() {
    uint8_t out[16];
    const uint8_t pl[3] = {0xAA, 0xBB, 0xCC};
    const size_t n = encode(0x10, pl, 3, out, sizeof(out));
    TEST_ASSERT_TRUE(n >= 5);                   // flags + body, at least
    TEST_ASSERT_EQUAL_UINT8(kSof, out[0]);      // opens with a flag
    TEST_ASSERT_EQUAL_UINT8(kSof, out[n - 1]);  // closes with a flag
    TEST_ASSERT_EQUAL_UINT(0, encode(0x10, pl, 3, out, 4));               // does not fit
    TEST_ASSERT_EQUAL_UINT(0, encode(0x10, nullptr, 3, out, sizeof(out))); // null payload
}

void test_round_trip() {
    uint8_t out[300];
    const uint8_t pl[4] = {1, 2, 3, 4};
    const size_t n = encode(Ping, pl, 4, out, sizeof(out));
    Parser p;
    uint8_t type = 0;
    TEST_ASSERT_EQUAL_INT(1, feedAll(p, out, n, &type));
    TEST_ASSERT_EQUAL_UINT8(Ping, type);
    TEST_ASSERT_EQUAL_UINT8(4, p.length());
    TEST_ASSERT_EQUAL_UINT8(3, p.payload()[2]);
}

// A payload byte equal to the flag or the escape must survive (it gets stuffed on the wire).
void test_payload_with_flag_bytes() {
    uint8_t out[16];
    const uint8_t pl[3] = {kSof, kEsc, 0x42};
    const size_t n = encode(0x33, pl, 3, out, sizeof(out));
    Parser p;
    TEST_ASSERT_EQUAL_INT(1, feedAll(p, out, n));
    TEST_ASSERT_EQUAL_UINT8(3, p.length());
    TEST_ASSERT_EQUAL_UINT8(kSof, p.payload()[0]);
    TEST_ASSERT_EQUAL_UINT8(kEsc, p.payload()[1]);
    TEST_ASSERT_EQUAL_UINT8(0x42, p.payload()[2]);
}

void test_empty_payload() {
    uint8_t out[8];
    const size_t n = encode(Pong, nullptr, 0, out, sizeof(out));
    Parser p;
    uint8_t type = 0;
    TEST_ASSERT_EQUAL_INT(1, feedAll(p, out, n, &type));
    TEST_ASSERT_EQUAL_UINT8(Pong, type);
    TEST_ASSERT_EQUAL_UINT8(0, p.length());
}

void test_bad_crc_rejected() {
    uint8_t out[16];
    const uint8_t pl[2] = {0x55, 0x66};
    const size_t n = encode(0x20, pl, 2, out, sizeof(out));
    out[3] ^= 0x01;  // corrupt the first payload byte (stays a normal, non-flag byte)
    Parser p;
    TEST_ASSERT_EQUAL_INT(0, feedAll(p, out, n));
    TEST_ASSERT_EQUAL_UINT32(1, p.bad());  // counted as lost
}

// The count of dropped frames: one per damaged frame, none for good frames back to back.
void test_bad_count() {
    uint8_t buf[64];
    size_t k = 0;
    const uint8_t pl[2] = {0x55, 0x66};
    k += encode(Ping, pl, 2, buf + k, sizeof(buf) - k);
    const size_t second = k;
    k += encode(Pong, pl, 2, buf + k, sizeof(buf) - k);
    k += encode(Ping, nullptr, 0, buf + k, sizeof(buf) - k);
    Parser p;
    TEST_ASSERT_EQUAL_INT(3, feedAll(p, buf, k));
    TEST_ASSERT_EQUAL_UINT32(0, p.bad());
    buf[second + 3] ^= 0x01;  // damage the second frame's payload
    Parser q;
    TEST_ASSERT_EQUAL_INT(2, feedAll(q, buf, k));
    TEST_ASSERT_EQUAL_UINT32(1, q.bad());
}

void test_resync_after_garbage() {
    uint8_t frame[16];
    const uint8_t pl[2] = {0x01, 0x02};
    const size_t n = encode(Ping, pl, 2, frame, sizeof(frame));
    // Junk, including a stray flag, before a good frame: the flag resynchronises cleanly.
    uint8_t buf[32];
    size_t k = 0;
    buf[k++] = 0x00;
    buf[k++] = kSof;  // false start
    buf[k++] = 0xFF;
    for (size_t i = 0; i < n; ++i) buf[k++] = frame[i];
    Parser p;
    uint8_t type = 0;
    TEST_ASSERT_EQUAL_INT(1, feedAll(p, buf, k, &type));
    TEST_ASSERT_EQUAL_UINT8(Ping, type);
}

void test_two_frames_back_to_back() {
    uint8_t buf[32];
    size_t k = 0;
    k += encode(Ping, nullptr, 0, buf + k, sizeof(buf) - k);
    const uint8_t pl[1] = {0x99};
    k += encode(Pong, pl, 1, buf + k, sizeof(buf) - k);
    Parser p;
    TEST_ASSERT_EQUAL_INT(2, feedAll(p, buf, k));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_encode_shape);
    RUN_TEST(test_round_trip);
    RUN_TEST(test_payload_with_flag_bytes);
    RUN_TEST(test_empty_payload);
    RUN_TEST(test_bad_crc_rejected);
    RUN_TEST(test_bad_count);
    RUN_TEST(test_resync_after_garbage);
    RUN_TEST(test_two_frames_back_to_back);
    return UNITY_END();
}
