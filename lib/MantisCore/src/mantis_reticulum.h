// Mantis - Reticulum over LoRa: the KISS framing and the commands of the RNode protocol (how a host running
// Reticulum drives an RNode over a serial line), the RNode on-air framing, and the Reticulum packets and
// announces a passive listener can read.
//
// Pure C++, no hardware and no crypto library: the firmware hashes and checks signatures.
//
// - KISS: frames between FEND (0xC0) bytes, the first byte the command; FEND and FESC (0xDB) inside are
//   escaped as FESC TFEND (0xDC) / FESC TFESC (0xDD). KissDecoder takes the bytes as they come.
// - RNode on the air: each LoRa frame starts with one header byte - a random sequence in the upper nibble,
//   the split flag in bit 0. A packet longer than 254 bytes goes as two frames with the same header (255
//   bytes, then the rest); Reassembler puts them back together.
// - Reticulum packet: flags (access code, header type, context flag, transport type, destination type,
//   packet type), hops, then one 16-byte hash (header 1: the destination) or two (header 2: the transport
//   node, then the destination), a context byte and the data. Packets with an interface access code are
//   masked: only that flag can be read.
// - Announce: public key (64: X25519 then Ed25519), name hash (10, the first bytes of SHA-256 of the
//   app name and aspects, e.g. "lxmf.delivery"), random hash (10), a ratchet key (32) when the context flag
//   is set, the Ed25519 signature (64) of destination hash, public key, name hash, random hash, ratchet and
//   app data, then the app data - for LXMF a msgpack list whose first item is the display name.
// Host tests: test/test_reticulum.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::reticulum {

// ---- KISS and the RNode protocol -------------------------------------------------------------------

constexpr uint8_t kFend = 0xC0, kFesc = 0xDB, kTfend = 0xDC, kTfesc = 0xDD;

enum Cmd : uint8_t {
    CmdData = 0x00, CmdFrequency = 0x01, CmdBandwidth = 0x02, CmdTxPower = 0x03, CmdSf = 0x04, CmdCr = 0x05,
    CmdRadioState = 0x06, CmdRadioLock = 0x07, CmdDetect = 0x08, CmdLeave = 0x0A, CmdStALock = 0x0B,
    CmdLtALock = 0x0C, CmdReady = 0x0F, CmdStatRx = 0x21, CmdStatTx = 0x22, CmdStatRssi = 0x23, CmdStatSnr = 0x24,
    CmdBlink = 0x30, CmdRandom = 0x40, CmdPlatform = 0x48, CmdMcu = 0x49, CmdFwVersion = 0x50, CmdReset = 0x55,
    CmdError = 0x90,
};
constexpr uint8_t kDetectReq = 0x73, kDetectResp = 0x46;
constexpr uint8_t kPlatformEsp32 = 0x80, kMcuEsp32 = 0x81;
constexpr uint8_t kRadioOff = 0x00, kRadioOn = 0x01;
constexpr int kRssiOffset = 157;       // RSSI is sent as rssi + 157 in one byte
constexpr size_t kHwMtu = 508;         // the largest packet the host sends
constexpr uint8_t kFwMajor = 1, kFwMinor = 0x56;  // the protocol version followed (RNode firmware 1.86)

// Encodes one frame (command + escaped data). Returns the length, 0 if it does not fit.
size_t kissEncode(uint8_t cmd, const uint8_t* data, size_t len, uint8_t* out, size_t cap);

// Takes the bytes from the host one at a time; a frame is complete when feed() returns true, with its
// command and data. Bytes outside frames are reported too (they are not KISS: a person typing).
class KissDecoder {
public:
    bool feed(uint8_t b);  // true: a frame ended (command(), data(), length())
    uint8_t command() const { return cmd_; }
    const uint8_t* data() const { return buf_; }
    size_t length() const { return len_; }
    bool outside() const { return outside_; }  // the last byte was outside any frame
    void reset();

private:
    uint8_t buf_[kHwMtu + 8];
    size_t len_ = 0;
    uint8_t cmd_ = 0;
    bool inFrame_ = false;
    bool haveCmd_ = false;
    bool escape_ = false;
    bool outside_ = false;
};

uint32_t be32(const uint8_t* p);

// How an RNode (firmware 1.86, SX126x) turns what the host sets into the radio settings - both ends must
// agree on them. cr is the denominator, 5-8 (4/5..4/8).
uint8_t sx126xBwCode(uint32_t bwHz);   // the SX126x bandwidth at or above bwHz (500 kHz above 250 kHz)
uint32_t sx126xBwHz(uint8_t code);     // that bandwidth as the RNode reports it (7800, 10400 ... 500000)
uint32_t bitrate(uint8_t sf, uint32_t bwHz, uint8_t cr);         // bits per second
uint16_t preambleSymbols(uint8_t sf, uint32_t bwHz, uint8_t cr); // 24 ms of preamble (6 ms above 30 kbit/s), at least 18
bool lowDataRate(uint8_t sf, uint32_t bwHz);  // on when a symbol lasts more than 16 ms, in whole milliseconds

// ---- RNode on the air ------------------------------------------------------------------------------

constexpr size_t kLoraMax = 255;         // one LoRa frame
constexpr uint8_t kFlagSplit = 0x01;
// How a packet of `len` bytes goes on the air: one or two frames, each the header then a part.
// split(len) = len > 254. Frame i (0 or 1): its part starts at partStart(i) and is partLen(len, i) long.
inline bool split(size_t len) { return len > kLoraMax - 1; }
inline size_t partStart(int i) { return i == 0 ? 0 : kLoraMax - 1; }
size_t partLen(size_t len, int i);

// Puts split packets back together. feed() takes one received LoRa frame (with its header byte); it
// returns true when a whole packet is ready (packet(), length()).
class Reassembler {
public:
    bool feed(const uint8_t* frame, size_t len);
    const uint8_t* packet() const { return buf_; }
    size_t length() const { return len_; }

private:
    uint8_t buf_[2 * kLoraMax];
    size_t len_ = 0;
    int seq_ = -1;  // the sequence of the first half held, -1 = none
};

// ---- Reticulum packets ------------------------------------------------------------------------------

constexpr size_t kHashLen = 16;
enum PacketType : uint8_t { Data = 0, Announce = 1, LinkRequest = 2, Proof = 3 };
enum DestType : uint8_t { Single = 0, Group = 1, Plain = 2, Link = 3 };

struct Packet {
    uint8_t flags = 0;
    bool ifac() const { return (flags & 0x80) != 0; }       // masked with an interface access code
    uint8_t headerType() const { return (flags >> 6) & 1; } // 0 = one hash, 1 = transport + destination
    bool contextFlag() const { return (flags & 0x20) != 0; }
    uint8_t transportType() const { return (flags >> 4) & 1; }
    uint8_t destType() const { return (flags >> 2) & 3; }
    uint8_t packetType() const { return flags & 3; }
    uint8_t hops = 0;
    const uint8_t* transportId = nullptr;  // header 2
    const uint8_t* destination = nullptr;
    uint8_t context = 0;
    const uint8_t* data = nullptr;
    size_t dataLen = 0;
};
// False when too short, or masked (ifac): then only flags and hops are set.
bool parsePacket(const uint8_t* in, size_t len, Packet& p);

struct AnnounceInfo {
    const uint8_t* publicKey = nullptr;  // 64: X25519 (32) then Ed25519 (32)
    const uint8_t* nameHash = nullptr;   // 10
    const uint8_t* randomHash = nullptr; // 10
    const uint8_t* ratchet = nullptr;    // 32, or null
    const uint8_t* signature = nullptr;  // 64
    const uint8_t* appData = nullptr;
    size_t appDataLen = 0;
};
bool parseAnnounce(const Packet& p, AnnounceInfo& a);
// What the signature covers: destination, public key, name hash, random hash, ratchet, app data.
size_t signedData(const Packet& p, const AnnounceInfo& a, uint8_t* out, size_t cap);

// The display name in announce app data: the first item of a msgpack list (str or bin), or the bytes
// themselves when they are not msgpack and read as text. Copies at most cap-1 bytes; false if none.
bool displayName(const uint8_t* appData, size_t len, char* out, size_t cap);

// Reticulum 1.6 ends the app data of an announce with a stamp extension: 0xC1, flags, a 14-byte stamp and
// a 2-byte link cost (the signature covers it).
constexpr uint8_t kStampMarker = 0xC1;
constexpr size_t kStampExtLen = 18;
bool hasStamp(const uint8_t* appData, size_t len);

// The known applications by name hash ("LXMF", "NomadNet node"...), "" if unknown.
const char* appName(const uint8_t nameHash[10]);
const char* packetTypeName(uint8_t type);  // "data", "announce", "link request", "proof"

}  // namespace mantis::reticulum
