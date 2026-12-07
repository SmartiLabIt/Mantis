// Mantis - time-based one-time passwords (TOTP, RFC 6238), the codes of Google Authenticator & co.
//
// Pure C++, no hardware: SHA-1, HMAC-SHA1, base32 decoding and the TOTP truncation, so the device can
// show 2FA codes from a shared secret, using its real-time clock for the time. Host tests check it
// against the RFC 6238 vectors (test/test_totp).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::totp {

// Decode a base32 secret (RFC 4648; the Google Authenticator form). Spaces, dashes and '=' padding are
// ignored and the case does not matter. Returns the number of key bytes written, or -1 on a bad
// character or if it does not fit in outCap.
int base32Decode(const char* base32, uint8_t* out, size_t outCap);

// The TOTP code for a key at a unix time: the counter is unixTime / period, HMAC-SHA1 over it, then the
// RFC 4226 dynamic truncation to `digits` decimal digits.
uint32_t codeAt(const uint8_t* key, size_t keyLen, uint64_t unixTime, uint32_t period, int digits);

// Convenience: decode a base32 secret and return its 6-digit, 30-second code at unixTime, or -1 if the
// secret is invalid.
int32_t codeFor(const char* base32Secret, uint64_t unixTime);

}  // namespace mantis::totp
