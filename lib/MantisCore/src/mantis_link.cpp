// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_link.h"

namespace mantis::link {

uint8_t crc8(const uint8_t* data, size_t n) {
    uint8_t crc = 0x00;
    for (size_t i = 0; i < n; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x07) : static_cast<uint8_t>(crc << 1);
        }
    }
    return crc;
}

size_t encode(uint8_t type, const uint8_t* payload, uint8_t len, uint8_t* out, size_t cap) {
    if (len > 0 && payload == nullptr) return 0;

    uint8_t body[2u + kMaxPayload + 1u];  // type + len + payload + crc
    body[0] = type;
    body[1] = len;
    for (uint8_t i = 0; i < len; ++i) body[2 + i] = payload[i];
    body[2 + len] = crc8(body, static_cast<size_t>(2) + len);
    const size_t bodyN = static_cast<size_t>(3) + len;

    size_t pos = 0;
    if (cap < 1) return 0;
    out[pos++] = kSof;
    for (size_t i = 0; i < bodyN; ++i) {
        const uint8_t b = body[i];
        if (b == kSof || b == kEsc) {       // escape a flag or an escape byte inside the body
            if (pos + 2 > cap) return 0;
            out[pos++] = kEsc;
            out[pos++] = static_cast<uint8_t>(b ^ 0x20);
        } else {
            if (pos + 1 > cap) return 0;
            out[pos++] = b;
        }
    }
    if (pos + 1 > cap) return 0;
    out[pos++] = kSof;
    return pos;
}

bool Parser::validate() {
    if (n_ < 3 || n_ > sizeof(buf_)) return false;      // too short, or overflowed
    const uint8_t type = buf_[0];
    const uint8_t len = buf_[1];
    if (n_ != static_cast<uint16_t>(len) + 3) return false;  // body is type+len+payload+crc
    if (crc8(buf_, static_cast<size_t>(len) + 2) != buf_[len + 2]) return false;
    type_ = type;
    len_ = len;
    for (uint8_t i = 0; i < len; ++i) payload_[i] = buf_[2 + i];
    return true;
}

void Parser::reset() {
    collecting_ = false;
    esc_ = false;
    n_ = 0;
}

bool Parser::feed(uint8_t b) {
    if (b == kSof) {                         // a flag ends the current frame and opens the next
        const bool ok = (n_ > 0) ? validate() : false;
        if (n_ > 0 && !ok) ++bad_;
        n_ = 0;
        esc_ = false;
        collecting_ = true;
        return ok;
    }
    if (!collecting_) return false;          // bytes before the first flag are noise
    if (b == kEsc) {
        esc_ = true;
        return false;
    }
    const uint8_t v = esc_ ? static_cast<uint8_t>(b ^ 0x20) : b;
    esc_ = false;
    if (n_ < sizeof(buf_)) buf_[n_++] = v;
    else if (n_ < 0xFFFF) ++n_;              // keep counting so validate() sees the overflow, no write
    return false;
}

}  // namespace mantis::link
