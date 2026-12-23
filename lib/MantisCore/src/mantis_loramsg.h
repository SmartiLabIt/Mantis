// Mantis - the LoRa Messaging frame: short text between Mantis units on a private channel.
//
// Pure C++, no hardware: the framing only. The firmware encrypts the body with AES-128-GCM under the
// channel key; this header is the GCM additional data (sent in clear, authenticated), ivFor() builds the
// 12-byte nonce from it. A frame on the air is:
//
//   'M' 'X' | version | type | channel id | sender id (4, LE) | nonce (4, LE) | ciphertext | tag (8)
//
// The channel id is a one-byte hash of the channel name, a quick filter; the GCM tag is what proves a
// frame belongs to the channel (a wrong key fails it). A Text body is name length (1), name, text; an
// Ack body is the sender id and nonce of the frame it acknowledges. Dedup remembers the last frames
// seen, by sender and nonce, so a repeat (a retry, or two copies heard) is shown and acknowledged once.
// The Range test uses the same frame with two more types: a Ping carries a sequence number; the Pong
// that answers it carries the ping's sender, nonce and sequence, how the ping was heard (RSSI, SNR) and,
// when the answering unit has a GPS fix (and is not inside one of its exclusion zones), its position, so
// the pinging unit can tell the distance between the two. The Beacon is one way: a unit sends one at a fixed
// interval with a sequence number (a listener counts the ones it missed), the interval, the power and SF it
// was sent with, its name and, when it has a GPS fix outside its exclusion zones and shares it, its position.
// Host tests: test/test_loramsg.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::loramsg {

constexpr uint8_t kMagic0 = 'M';
constexpr uint8_t kMagic1 = 'X';
constexpr uint8_t kVersion = 1;
constexpr size_t kHeaderLen = 13;
constexpr size_t kTagLen = 8;
constexpr size_t kMaxName = 15;    // characters of a sender name
constexpr size_t kMaxText = 150;   // characters of a message
constexpr size_t kMaxFrame = kHeaderLen + 1 + kMaxName + kMaxText + kTagLen;  // 187: fits a LoRa packet

enum Type : uint8_t { Text = 1, Ack = 2, Ping = 3, Pong = 4, Beacon = 5 };

struct Header {
    uint8_t type = 0;
    uint8_t chan = 0;
    uint32_t src = 0;
    uint32_t nonce = 0;
};

uint8_t channelId(const char* name);  // the one-byte channel filter (FNV-1a, folded)

size_t packHeader(const Header& h, uint8_t* out);  // writes kHeaderLen bytes, returns kHeaderLen
// Reads the header of a frame; false if it is not ours (magic, version, too short to hold a tag).
bool parseHeader(const uint8_t* in, size_t len, Header& h);
void ivFor(const Header& h, uint8_t iv[12]);  // the GCM nonce: sender, nonce, type, channel, 0, 0

// Plaintext bodies (encrypted by the caller).
size_t packText(const char* name, const char* text, uint8_t* out, size_t cap);  // 0 if it does not fit
bool parseText(const uint8_t* in, size_t len, char* name, size_t nameCap, char* text, size_t textCap);
size_t packAck(uint32_t src, uint32_t nonce, uint8_t* out);  // 8 bytes
bool parseAck(const uint8_t* in, size_t len, uint32_t& src, uint32_t& nonce);

// Range test bodies.
struct PongInfo {
    uint32_t src = 0;    // the ping's sender
    uint32_t nonce = 0;  // the ping's nonce
    uint16_t seq = 0;    // the ping's sequence number
    int8_t rssi = 0;     // how the ping was heard: dBm
    int8_t snr = 0;      // dB
    bool hasPos = false; // the answering unit's position follows
    int32_t latE7 = 0;   // degrees x 10^7
    int32_t lonE7 = 0;
};
size_t packPing(uint16_t seq, uint8_t* out);  // 2 bytes
bool parsePing(const uint8_t* in, size_t len, uint16_t& seq);
size_t packPong(const PongInfo& p, uint8_t* out);  // 12 bytes, 20 with the position
bool parsePong(const uint8_t* in, size_t len, PongInfo& p);
constexpr size_t kMaxPong = 20;

// Beacon body: seq (2) interval s (2) dBm (1) SF (1) flags (1: bit 0 = a position follows) [lat (4) lon (4)]
// name length (1) name.
struct BeaconInfo {
    uint16_t seq = 0;
    uint16_t intervalS = 0;  // the sender's spacing, seconds
    int8_t dbm = 0;          // the power it was sent with
    uint8_t sf = 0;
    bool hasPos = false;
    int32_t latE7 = 0;       // degrees x 10^7
    int32_t lonE7 = 0;
    char name[kMaxName + 1] = "";
};
size_t packBeacon(const BeaconInfo& b, uint8_t* out);  // 8 bytes + the name, 8 more with the position
bool parseBeacon(const uint8_t* in, size_t len, BeaconInfo& b);
constexpr size_t kMaxBeacon = 16 + kMaxName;

// The last frames seen (sender, nonce): seen() records a new one and returns false, or returns true for
// one already there.
class Dedup {
public:
    static constexpr int kSize = 32;
    bool seen(uint32_t src, uint32_t nonce);
    void clear();

private:
    uint32_t src_[kSize] = {};
    uint32_t nonce_[kSize] = {};
    bool used_[kSize] = {};
    int head_ = 0;
};

}  // namespace mantis::loramsg
