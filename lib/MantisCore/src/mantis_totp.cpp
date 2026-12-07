// Mantis - TOTP (RFC 6238): SHA-1, HMAC-SHA1, base32, truncation. See mantis_totp.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_totp.h"

#include <cstring>

namespace mantis::totp {

namespace {

// ---- SHA-1 ------------------------------------------------------------------------------------
struct Sha1 {
    uint32_t h[5];
    uint64_t total;
    uint8_t block[64];
    size_t fill;

    static uint32_t rol(uint32_t v, int b) { return (v << b) | (v >> (32 - b)); }

    void init() {
        h[0] = 0x67452301;
        h[1] = 0xEFCDAB89;
        h[2] = 0x98BADCFE;
        h[3] = 0x10325476;
        h[4] = 0xC3D2E1F0;
        total = 0;
        fill = 0;
    }

    void process(const uint8_t* p) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = (p[i * 4] << 24) | (p[i * 4 + 1] << 16) | (p[i * 4 + 2] << 8) | p[i * 4 + 3];
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            const uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }

    void update(const uint8_t* data, size_t n) {
        total += n;
        while (n > 0) {
            const size_t take = 64 - fill < n ? 64 - fill : n;
            memcpy(block + fill, data, take);
            fill += take;
            data += take;
            n -= take;
            if (fill == 64) { process(block); fill = 0; }
        }
    }

    void final(uint8_t out[20]) {
        const uint64_t bits = total * 8;
        const uint8_t one = 0x80;
        update(&one, 1);
        const uint8_t zero = 0;
        while (fill != 56) update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; ++i) len[i] = (uint8_t)(bits >> (56 - i * 8));
        update(len, 8);
        for (int i = 0; i < 5; ++i) {
            out[i * 4] = (uint8_t)(h[i] >> 24);
            out[i * 4 + 1] = (uint8_t)(h[i] >> 16);
            out[i * 4 + 2] = (uint8_t)(h[i] >> 8);
            out[i * 4 + 3] = (uint8_t)h[i];
        }
    }
};

void sha1(const uint8_t* data, size_t n, uint8_t out[20]) {
    Sha1 s;
    s.init();
    s.update(data, n);
    s.final(out);
}

void hmacSha1(const uint8_t* key, size_t keyLen, const uint8_t* msg, size_t msgLen, uint8_t out[20]) {
    uint8_t k[64] = {0};
    if (keyLen > 64) {
        sha1(key, keyLen, k);  // long keys are hashed to 20 bytes
    } else {
        memcpy(k, key, keyLen);
    }
    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; ++i) {
        ipad[i] = k[i] ^ 0x36;
        opad[i] = k[i] ^ 0x5C;
    }
    Sha1 s;
    uint8_t inner[20];
    s.init();
    s.update(ipad, 64);
    s.update(msg, msgLen);
    s.final(inner);
    s.init();
    s.update(opad, 64);
    s.update(inner, 20);
    s.final(out);
}

uint32_t pow10(int n) {
    uint32_t v = 1;
    while (n-- > 0) v *= 10;
    return v;
}

}  // namespace

int base32Decode(const char* base32, uint8_t* out, size_t outCap) {
    if (base32 == nullptr || out == nullptr) return -1;
    uint32_t bits = 0;
    int nbits = 0;
    size_t n = 0;
    for (const char* p = base32; *p; ++p) {
        char c = *p;
        if (c == ' ' || c == '-' || c == '=') continue;
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a';
        else if (c >= '2' && c <= '7') v = c - '2' + 26;
        else return -1;
        bits = (bits << 5) | (uint32_t)v;
        nbits += 5;
        if (nbits >= 8) {
            nbits -= 8;
            if (n >= outCap) return -1;
            out[n++] = (uint8_t)((bits >> nbits) & 0xFF);
        }
    }
    return (int)n;
}

uint32_t codeAt(const uint8_t* key, size_t keyLen, uint64_t unixTime, uint32_t period, int digits) {
    if (period == 0) period = 30;
    const uint64_t counter = unixTime / period;
    uint8_t msg[8];
    for (int i = 0; i < 8; ++i) msg[i] = (uint8_t)(counter >> (56 - i * 8));
    uint8_t mac[20];
    hmacSha1(key, keyLen, msg, 8, mac);
    const int offset = mac[19] & 0x0F;
    const uint32_t bin = ((uint32_t)(mac[offset] & 0x7F) << 24) | ((uint32_t)mac[offset + 1] << 16) |
                         ((uint32_t)mac[offset + 2] << 8) | (uint32_t)mac[offset + 3];
    return bin % pow10(digits);
}

int32_t codeFor(const char* base32Secret, uint64_t unixTime) {
    uint8_t key[64];
    const int len = base32Decode(base32Secret, key, sizeof(key));
    if (len <= 0) return -1;
    return (int32_t)codeAt(key, (size_t)len, unixTime, 30, 6);
}

}  // namespace mantis::totp
