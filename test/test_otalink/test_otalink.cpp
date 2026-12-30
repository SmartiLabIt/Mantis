// Host unit tests of the update's link pieces (lib/MantisCore/src/mantis_otalink): pio test -e native
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>

#include "mantis_link.h"
#include "mantis_otalink.h"

namespace ol = mantis::otalink;
namespace link = mantis::link;

void setUp() {}
void tearDown() {}

// The sender's frame buffer in the firmware (link.cpp sendFrame).
constexpr size_t kSendBuffer = 300;

// A Data frame with the worst offset (every byte a flag) and `n` bytes of `data` must encode in the buffer.
static size_t encodedSize(const uint8_t* data, size_t n) {
    uint8_t payload[260];
    payload[0] = ol::Data;
    ol::put32(payload + 1, 0x7E7E7E7Eu);
    memcpy(payload + 5, data, n);
    uint8_t out[600];
    return link::encode(0x70, payload, static_cast<uint8_t>(5 + n), out, sizeof(out));
}

void test_plain_bytes_fill_the_chunk() {
    uint8_t data[400];
    memset(data, 0x41, sizeof(data));
    TEST_ASSERT_EQUAL_size_t(ol::kMaxChunk, ol::fitStuffed(data, sizeof(data), ol::kMaxChunk));
    TEST_ASSERT_EQUAL_size_t(10, ol::fitStuffed(data, 10, ol::kMaxChunk));  // the end of the image
}

void test_flags_take_two() {
    uint8_t data[400];
    memset(data, 0x7E, sizeof(data));
    TEST_ASSERT_EQUAL_size_t(ol::kMaxChunk / 2, ol::fitStuffed(data, sizeof(data), ol::kMaxChunk));
    data[0] = 0x41;  // 1 + 2 * 115 = 231, the next flag would make 233
    TEST_ASSERT_EQUAL_size_t(116, ol::fitStuffed(data, sizeof(data), ol::kMaxChunk));
}

void test_every_piece_fits_the_send_buffer() {
    uint8_t data[400];
    for (int pattern = 0; pattern < 4; ++pattern) {
        for (size_t i = 0; i < sizeof(data); ++i)
            data[i] = pattern == 0 ? 0x7E : pattern == 1 ? 0x7D : pattern == 2 ? static_cast<uint8_t>(i * 37) : 0x00;
        const size_t n = ol::fitStuffed(data, sizeof(data), ol::kMaxChunk);
        TEST_ASSERT_TRUE(n > 0);
        const size_t frame = encodedSize(data, n);
        TEST_ASSERT_TRUE_MESSAGE(frame > 0 && frame <= kSendBuffer, "a piece does not fit the send buffer");
        TEST_ASSERT_TRUE(5 + n <= link::kMaxPayload);
    }
}

// A PullData frame (op, offset, CRC-32 and the bytes) with a worst-case header fits as well.
void test_pull_piece_fits_the_send_buffer() {
    uint8_t data[400];
    memset(data, 0x7D, sizeof(data));
    for (int pattern = 0; pattern < 2; ++pattern) {
        if (pattern == 1)
            for (size_t i = 0; i < sizeof(data); ++i) data[i] = static_cast<uint8_t>(0x41 + i % 3);
        const size_t n = ol::fitStuffed(data, sizeof(data), ol::kMaxChunk);
        uint8_t payload[260];
        payload[0] = ol::PullData;
        ol::put32(payload + 1, 0x7E7E7E7Eu);
        ol::put32(payload + 5, 0x7D7D7D7Du);
        memcpy(payload + 9, data, n);
        uint8_t out[600];
        const size_t frame = link::encode(0x70, payload, static_cast<uint8_t>(9 + n), out, sizeof(out));
        TEST_ASSERT_TRUE(frame > 0 && frame <= kSendBuffer);
        TEST_ASSERT_TRUE(9 + n <= link::kMaxPayload);
    }
}

// The CRC-32 of zlib (the check value of "123456789"), in one piece or in several.
void test_crc32() {
    const uint8_t s[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, ol::crc32(s, sizeof(s)));
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, ol::crc32(s + 4, 5, ol::crc32(s, 4)));
    TEST_ASSERT_EQUAL_HEX32(0x00000000u, ol::crc32(s, 0));
    uint8_t one = 0x00;
    TEST_ASSERT_EQUAL_HEX32(0xD202EF8Du, ol::crc32(&one, 1));
}

// The test pattern: the same bytes on both boards, every value present, the link's flags included.
void test_pattern() {
    static uint8_t a[4096], b[4096];
    ol::testPattern(a, sizeof(a));
    ol::testPattern(b, sizeof(b));
    TEST_ASSERT_EQUAL_MEMORY(a, b, sizeof(a));
    bool seen[256] = {};
    for (size_t i = 0; i < sizeof(a); ++i) seen[a[i]] = true;
    for (int v = 0; v < 256; ++v) TEST_ASSERT_TRUE(seen[v]);
}

void test_put_get_32() {
    uint8_t b[4];
    ol::put32(b, 0x12345678u);
    TEST_ASSERT_EQUAL_UINT8(0x78, b[0]);
    TEST_ASSERT_EQUAL_UINT8(0x12, b[3]);
    TEST_ASSERT_EQUAL_UINT32(0x12345678u, ol::get32(b));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_plain_bytes_fill_the_chunk);
    RUN_TEST(test_flags_take_two);
    RUN_TEST(test_every_piece_fits_the_send_buffer);
    RUN_TEST(test_put_get_32);
    RUN_TEST(test_pull_piece_fits_the_send_buffer);
    RUN_TEST(test_crc32);
    RUN_TEST(test_pattern);
    return UNITY_END();
}
