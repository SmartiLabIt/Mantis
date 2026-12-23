// Mantis - reading Meshtastic LoRa packets: the radio presets, the clear header, the channel key and hash,
// the AES-CTR nonce, and the protobuf messages a node broadcasts (Data, User, Position, Telemetry).
//
// Pure C++, no hardware and no crypto library: the firmware decrypts with AES-CTR under the key and the
// nonce built here, then hands the plaintext to parseData() and the per-port parsers. On the air a
// Meshtastic packet is a 16-byte header in clear - destination, sender, packet id (all LE), flags (hop
// limit, want-ack, via-MQTT, hop start), a one-byte channel hash, next hop and relay node - then the
// encrypted Data protobuf. The public default channel uses the well-known key "AQ==" (expanded by
// defaultKey()), so its traffic (node info, positions, telemetry, public chat) is readable by anyone;
// private channels are not. Host tests: test/test_meshtastic.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::mesh {

constexpr uint8_t kSync = 0x2B;           // the Meshtastic LoRa sync word
constexpr uint8_t kPreamble = 16;         // symbols
constexpr size_t kHeaderLen = 16;
constexpr uint32_t kBroadcast = 0xFFFFFFFFu;

// The modem presets (bandwidth, spreading factor, coding rate 4/cr) and their default channel names.
struct Preset {
    const char* name;  // also the default channel name, which picks the frequency slot
    uint32_t bwHz;
    uint8_t sf;
    uint8_t cr;        // 5..8 = 4/5..4/8
};
int presetCount();
const Preset& preset(int i);  // 0 = LongFast, the default

// djb2, the hash Meshtastic uses to pick a channel's frequency slot.
uint32_t djb2(const char* s);
// The frequency of a channel in a region band (startHz..endHz, no spacing): the band is cut in slots of
// the preset's bandwidth and the channel name picks one. 0 if the bandwidth does not fit the band.
// EU 868: 869.4-869.65 MHz (LongFast: 869.525 MHz).
uint32_t frequencyHz(const char* channelName, uint32_t bwHz, uint32_t startHz = 869400000u,
                     uint32_t endHz = 869650000u);

struct Header {
    uint32_t dest = 0, from = 0, id = 0;
    uint8_t flags = 0;
    uint8_t channel = 0;    // the channel hash
    uint8_t nextHop = 0, relayNode = 0;
    uint8_t hopLimit() const { return flags & 0x07; }
    uint8_t hopStart() const { return (flags >> 5) & 0x07; }
    bool wantAck() const { return (flags & 0x08) != 0; }
    bool viaMqtt() const { return (flags & 0x10) != 0; }
    uint8_t hops() const { return hopStart() >= hopLimit() ? hopStart() - hopLimit() : 0; }  // relays so far
};
bool parseHeader(const uint8_t* in, size_t len, Header& h);  // false if shorter than the header

void defaultKey(uint8_t key[16]);  // the PSK "AQ==" (index 1) of the default public channel
// The channel hash in the header: XOR of the name's bytes XOR the XOR of the key's bytes.
uint8_t channelHash(const char* name, const uint8_t* key, size_t keyLen);
// The AES-CTR initial counter: packet id (8 bytes LE), sender (4 bytes LE), then 4 zero bytes.
void nonceFor(uint32_t packetId, uint32_t from, uint8_t nonce[16]);

// ---- protobuf ----

// A minimal protobuf reader: next() returns each field number with its wire type and value (varint /
// 32-bit / 64-bit in `value`, length-delimited in `data`/`len`). False at the end or on a malformed field.
class PbReader {
public:
    PbReader(const uint8_t* buf, size_t len) : p_(buf), end_(buf + len) {}
    bool next(uint32_t& field, uint8_t& wireType, uint64_t& value, const uint8_t*& data, size_t& len);
    bool ok() const { return ok_; }

private:
    bool varint(uint64_t& v);
    const uint8_t* p_;
    const uint8_t* end_;
    bool ok_ = true;
};

// Data, the decrypted payload: which app (port) and its bytes.
struct Data {
    uint32_t portnum = 0;
    const uint8_t* payload = nullptr;
    size_t payloadLen = 0;
    bool wantResponse = false;
    uint32_t requestId = 0;
};
bool parseData(const uint8_t* in, size_t len, Data& d);

// NODEINFO: the node's names and hardware.
struct User {
    char id[16] = "";        // "!a1b2c3d4"
    char longName[40] = "";
    char shortName[8] = "";
    uint32_t hwModel = 0;
    uint32_t role = 0;
    bool hasPublicKey = false;
    uint8_t publicKey[32] = {};  // its Curve25519 key, for direct messages (when hasPublicKey)
};
bool parseUser(const uint8_t* in, size_t len, User& u);

// POSITION: latitude/longitude in 1e-7 degrees, altitude in metres.
struct Position {
    bool hasLatLon = false;
    int32_t latI = 0, lonI = 0;
    bool hasAlt = false;
    int32_t altitude = 0;
    uint32_t time = 0;           // Unix seconds, 0 if not sent
    uint32_t precisionBits = 0;  // 0 or 32 = full precision; fewer = the position is rounded on purpose
    uint32_t satsInView = 0;
};
bool parsePosition(const uint8_t* in, size_t len, Position& p);

// TELEMETRY: the device metrics variant (battery, voltage, channel use, uptime).
struct DeviceMetrics {
    bool has = false;
    uint32_t battery = 0;   // percent; 101 = powered from outside
    float voltage = 0;
    float channelUtil = 0;  // percent of the time the channel was busy
    float airUtilTx = 0;    // percent of the time this node transmitted
    uint32_t uptime = 0;    // seconds
};
bool parseTelemetry(const uint8_t* in, size_t len, DeviceMetrics& m);

// Names for display ("text", "position", ...; a role; the hardware models known here, else "").
const char* portName(uint32_t port);
const char* roleName(uint32_t role);
const char* hwModelName(uint32_t hw);

constexpr uint32_t kPortText = 1;
constexpr uint32_t kPortPosition = 3;
constexpr uint32_t kPortNodeInfo = 4;
constexpr uint32_t kPortRouting = 5;
constexpr uint32_t kPortTelemetry = 67;
constexpr uint32_t kPortTraceroute = 70;
constexpr uint32_t kPortNeighborInfo = 71;
constexpr uint32_t kPortMapReport = 73;

// ---- sending -----------------------------------------------------------------------------------
//
// What a node puts on the air, as the Meshtastic firmware does: the 16-byte header (the originator sets
// hop start = hop limit, next hop 0 = no preference, relay node = the last byte of its own number), then
// the Data protobuf encrypted with the channel key (AES-CTR, nonceFor) - or, for a direct message to a
// node whose key is known, with the pair's Curve25519 key (AES-256-CCM, 8-byte tag, then the 4-byte
// extra nonce: 12 bytes more).

constexpr uint8_t kDefaultHopLimit = 3;
constexpr size_t kPkiOverhead = 12;    // CCM tag 8 + extra nonce 4
constexpr size_t kMaxLoraPayload = 255;
constexpr uint32_t kHwPrivate = 255;   // HardwareModel PRIVATE_HW
constexpr uint32_t kRoleClientMute = 1;  // a client that does not rebroadcast
constexpr uint32_t kRoutingNone = 0;   // Routing.Error NONE: the ack
constexpr uint32_t kRoutingPkiUnknownPubkey = 35;

// Header flags: hop limit (3 bits), want-ack, hop start (3 bits).
uint8_t makeFlags(uint8_t hopLimit, bool wantAck, uint8_t hopStart);
void writeHeader(const Header& h, uint8_t out[16]);

// A minimal protobuf writer into a fixed buffer; ok() turns false if it ran out of room.
class PbWriter {
public:
    PbWriter(uint8_t* buf, size_t cap) : buf_(buf), cap_(cap) {}
    void varint(uint32_t field, uint64_t v);
    void fixed32(uint32_t field, uint32_t v);
    void sfixed32(uint32_t field, int32_t v) { fixed32(field, static_cast<uint32_t>(v)); }
    void bytes(uint32_t field, const uint8_t* d, size_t n);
    void string(uint32_t field, const char* s);
    size_t length() const { return n_; }
    bool ok() const { return ok_; }

private:
    void raw(uint8_t b);
    void rawVarint(uint64_t v);
    uint8_t* buf_;
    size_t cap_;
    size_t n_ = 0;
    bool ok_ = true;
};

// Data: portnum, payload, want_response, request_id (an answer: the id it answers), bitfield (bit 1
// mirrors want_response). Returns the length, 0 if it does not fit.
struct DataOut {
    uint32_t portnum = 0;
    const uint8_t* payload = nullptr;
    size_t payloadLen = 0;
    bool wantResponse = false;
    uint32_t requestId = 0;
};
size_t encodeData(const DataOut& d, uint8_t* out, size_t cap);
// User (node info): "!xxxxxxxx", long and short name, hardware, role, public key (32 bytes or none).
size_t encodeUser(uint32_t nodeNum, const char* longName, const char* shortName, uint32_t hwModel, uint32_t role,
                  const uint8_t* publicKey, uint8_t* out, size_t cap);
// Position: latitude / longitude (1e-7 degrees), altitude, time, and how many bits of precision are kept.
size_t encodePosition(int32_t latI, int32_t lonI, int32_t altitude, uint32_t time, uint32_t precisionBits,
                      uint8_t* out, size_t cap);
// Keeps the top `bits` of a coordinate and centres it in the cell, as the firmware does before sending
// a position on a channel with reduced precision (32 = unchanged).
int32_t reducePrecision(int32_t v, uint32_t bits);
// Routing: the error reason (NONE = an ack), optionally the ack proof.
size_t encodeRouting(uint32_t errorReason, const uint8_t* proof, size_t proofLen, uint8_t* out, size_t cap);
bool parseRouting(const uint8_t* in, size_t len, uint32_t& errorReason);

// The AES-CCM nonce of a direct message (13 bytes): packet id, extra nonce, sender (all LE), a zero.
void ccmNonce(uint32_t packetId, uint32_t from, uint32_t extraNonce, uint8_t nonce[13]);
// The input of an ack proof (HMAC-SHA256 under the pair key, first kAckProofLen bytes): "ack", the ack's
// from, to and request id (LE), then the encoded Routing without its proof. Returns the length.
constexpr size_t kAckProofLen = 8;
size_t ackProofInput(uint32_t from, uint32_t to, uint32_t requestId, const uint8_t* routing, size_t routingLen,
                     uint8_t* out, size_t cap);

// A channel key from its PSK, as the firmware expands it: none (0 bytes) = no encryption, one byte = the
// default key numbered (1 = the default itself), a short key padded with zeros to 16, then 16 or 32.
// Returns the key length (0 = no encryption).
size_t expandPsk(const uint8_t* psk, size_t pskLen, uint8_t key[32]);
// A PSK as the apps show it - base64 ("AQ==") - or in hex, 1 to 32 bytes. Returns its length, 0 if the
// text is not one.
size_t decodePsk(const char* text, uint8_t out[32]);
// The hop limit of an answer (an ack): the hops the request took, with a margin of two, within the
// configured limit - or that many if the request took more; the configured limit when the request does
// not say (hop start 0, older firmware).
uint8_t hopLimitForResponse(uint8_t hopStart, uint8_t hopLimit, uint8_t configured = kDefaultHopLimit);

}  // namespace mantis::mesh
