// Mantis - reading MeshCore LoRa packets: the radio presets, the packet framing (header, transport codes,
// path), the node advert, and the payloads a passive listener can see into.
//
// Pure C++, no hardware and no crypto library: the firmware checks the MAC (HMAC-SHA256) and decrypts
// (AES-128-ECB) with the channel key, then hands the plaintext to parseText(). On the air a MeshCore packet
// is [header][transport codes, optional][path length][path][payload]. The header packs the route type
// (flood or direct, with or without transport codes), the payload type and the payload version. The path
// lists the repeaters a flood packet went through (a hash of each one's public key, 1 to 3 bytes). Adverts
// are sent in clear and signed: the node's public key, its clock, its type, an optional position and its
// name. Group messages are encrypted with the channel's key - the public channel's is published, a
// "#hashtag" channel's is derived from its name - so they can be read; direct messages are encrypted
// between two nodes' keys and only their one-byte source and destination hashes are visible.
// Host tests: test/test_meshcore.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::meshcore {

constexpr uint8_t kSync = 0x12;      // the LoRa sync word MeshCore uses (the "private" one)
constexpr uint8_t kPreamble = 16;    // symbols
constexpr size_t kPubKeyLen = 32;    // Ed25519
constexpr size_t kSignatureLen = 64;
constexpr size_t kMacLen = 2;        // HMAC-SHA256, truncated
constexpr size_t kBlock = 16;        // AES block
constexpr size_t kMaxPath = 64;      // path bytes
constexpr size_t kMaxPayload = 184;
constexpr size_t kMaxName = 32;      // advert data is 32 bytes at most

// The community radio presets of the EU 868 band (frequency, bandwidth, spreading factor, coding rate).
struct Preset {
    const char* name;
    const char* where;  // where it is used
    uint32_t freqHz;
    uint32_t bwHz;
    uint8_t sf;
    uint8_t cr;         // 5..8 = 4/5..4/8 (the receiver reads it from the packet header)
};
int presetCount();
const Preset& preset(int i);  // 0 = EU/UK Narrow, the current EU default

enum RouteType : uint8_t { TransportFlood = 0, Flood = 1, Direct = 2, TransportDirect = 3 };
enum PayloadType : uint8_t {
    Req = 0x00, Response = 0x01, TxtMsg = 0x02, Ack = 0x03, Advert = 0x04, GrpTxt = 0x05, GrpData = 0x06,
    AnonReq = 0x07, PathRet = 0x08, Trace = 0x09, Multipart = 0x0A, Control = 0x0B, RawCustom = 0x0F,
};

struct Packet {
    uint8_t header = 0;
    uint8_t routeType() const { return header & 0x03; }
    uint8_t payloadType() const { return (header >> 2) & 0x0F; }
    uint8_t version() const { return header >> 6; }  // 0 = v1 (1-byte hashes, 2-byte MAC)
    bool flood() const { return routeType() == Flood || routeType() == TransportFlood; }
    bool transport() const { return routeType() == TransportFlood || routeType() == TransportDirect; }
    uint16_t transportCode[2] = {0, 0};
    uint8_t pathLenByte = 0;  // as sent: bits 0-5 hop count, bits 6-7 hash size - 1
    uint8_t hashSize = 1;     // bytes per path entry
    uint8_t hopCount = 0;     // path entries (the repeaters a flood went through so far)
    const uint8_t* path = nullptr;
    size_t pathBytes = 0;
    const uint8_t* payload = nullptr;
    size_t payloadLen = 0;
};
// False if the packet is malformed: too short, a reserved path hash size, a path over 64 bytes, no
// payload or one over 184 bytes.
bool parsePacket(const uint8_t* in, size_t len, Packet& p);
// An FNV-1a hash of the payload type and payload (and the path length for a trace), the way MeshCore
// tells a repeated copy of a packet from a new one: relays change the path, not the payload.
uint32_t packetId(const Packet& p);

// ADVERT: a node announces itself, in clear.
enum NodeType : uint8_t { TypeNone = 0, TypeChat = 1, TypeRepeater = 2, TypeRoom = 3, TypeSensor = 4 };
struct AdvertInfo {
    const uint8_t* pubKey = nullptr;     // 32 bytes
    uint32_t timestamp = 0;              // the node's own clock (Unix seconds)
    const uint8_t* signature = nullptr;  // 64 bytes, Ed25519 over the key, the timestamp and the app data
    uint8_t flags = 0;
    uint8_t type = TypeNone;
    bool hasLocation = false;
    int32_t latE6 = 0, lonE6 = 0;        // degrees x 1 000 000
    char name[kMaxName + 1] = "";
};
bool parseAdvert(const uint8_t* payload, size_t len, AdvertInfo& a);

// GRP_TXT / GRP_DATA: channel hash (the first byte of SHA-256 of the channel key), MAC, ciphertext.
struct GroupInfo {
    uint8_t channelHash = 0;
    const uint8_t* mac = nullptr;
    const uint8_t* cipher = nullptr;
    size_t cipherLen = 0;  // a multiple of 16
};
bool parseGroup(const uint8_t* payload, size_t len, GroupInfo& g);

// REQ / RESPONSE / TXT_MSG / PATH: destination and source hashes (the first byte of each node's public
// key), then the MAC and the ciphertext under the two nodes' shared key.
struct AddressedInfo {
    uint8_t dest = 0, src = 0;
    size_t cipherLen = 0;
};
bool parseAddressed(const uint8_t* payload, size_t len, AddressedInfo& a);

// ANON_REQ: destination hash and the sender's whole public key (a login to a repeater or a room).
struct AnonInfo {
    uint8_t dest = 0;
    const uint8_t* pubKey = nullptr;
};
bool parseAnon(const uint8_t* payload, size_t len, AnonInfo& a);

// TRACE: tag, auth code, flags (path hash size in the low 2 bits) and the path to trace; on the way the
// packet's own path collects each hop's SNR (x4, signed).
struct TraceInfo {
    uint32_t tag = 0;
    uint8_t hashSize = 1;
    uint8_t hops = 0;  // entries in the path to trace
};
bool parseTrace(const uint8_t* payload, size_t len, TraceInfo& t);

// CONTROL: unencrypted; the sub-type is the upper nibble of the first byte (0x8 discover request, 0x9
// discover response: node type in the low nibble, SNR x4, tag, public key or its first 8 bytes).
struct ControlInfo {
    uint8_t subType = 0;
    uint8_t nodeType = 0;  // discover response
    int8_t snrX4 = 0;      // discover response
    const uint8_t* key = nullptr;
    size_t keyLen = 0;
};
bool parseControl(const uint8_t* payload, size_t len, ControlInfo& c);

// A decrypted text: timestamp, text type (0 plain, 1 CLI, 2 signed: a 4-byte key prefix comes first, 3
// CLI command) and the attempt, then the text without the zero padding. For a group message the text is
// "<sender name>: <message>"; splitSender() cuts it.
struct TextInfo {
    uint32_t timestamp = 0;
    uint8_t txtType = 0;
    uint8_t attempt = 0;
    const char* text = nullptr;
    size_t textLen = 0;
};
bool parseText(const uint8_t* plain, size_t len, TextInfo& t);
// Splits "name: body": copies the name (at most nameCap - 1 bytes) and points body past ": ". False (and
// the whole text as the body) when there is no ": " in the first 32 bytes.
bool splitSender(const char* text, size_t len, char* name, size_t nameCap, const char*& body, size_t& bodyLen);

// The public channel's published key, and a channel key written as 32 or 64 hex digits or as base64
// (16 or 32 bytes). Returns the key length, 0 if the text is not a key.
void publicKey(uint8_t key[16]);
size_t decodeKey(const char* text, uint8_t out[32]);

const char* nodeTypeName(uint8_t type);       // "chat", "repeater", "room", "sensor", ""
const char* payloadTypeName(uint8_t type);    // "advert", "group text", ...
const char* routeTypeName(uint8_t route);     // "flood", "direct", ...

}  // namespace mantis::meshcore
