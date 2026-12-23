// Mantis - tool "meshcore": a MeshCore node - it reads the mesh and takes part in it.
//
// It runs on the board with the display (the S3) and drives the SX1262 on the C5 over the link: it
// listens with a MeshCore radio preset (EU/UK Narrow by default: 869.618 MHz, SF8, 62.5 kHz, sync 0x12,
// 16-symbol preamble) and reads every packet's clear framing - route, payload type, the repeaters it went
// through. Adverts are in clear: each node's name, type (chat, repeater, room, sensor), position and public
// key fill the node list. Group messages are decrypted on the channels whose key is known - the public
// channel always, plus up to four more (a "#hashtag" channel, whose key comes from its name, or a private
// one with its key). Direct messages between other nodes stay encrypted: the traffic log shows their
// source and destination hashes.
//
// It is a chat node of its own too, that never repeats: an Ed25519 identity kept on the device (its public
// key is its address), a name, and adverts signed with it - a zero-hop one to its neighbours when it
// starts, a flood one through the mesh when asked; optionally the position, rounded or precise, never from
// inside a GPS exclusion zone. It sends text to a channel, and direct messages to a node whose advert it
// heard - encrypted with the pair's key (X25519 from the two Ed25519 keys, AES-128 with an HMAC tag), sent
// by flood, retried twice until the ack comes back - and acknowledges the direct messages it receives,
// returning the path they came by. Every send goes through the C5, which listens before talking and keeps
// the band's duty cycle.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::meshcoretool {

constexpr int kMaxNodes = 40;
constexpr int kMaxChat = 40;
constexpr int kMaxChannels = 5;  // the public channel + 4
constexpr int kMaxLog = 16;
constexpr int kMaxOther = 8;
constexpr int kMaxPathKept = 8;  // repeaters of a node's last advert kept for display

struct Node {
    uint8_t pubKey[32] = {};
    char name[33] = "";
    uint8_t type = 0;              // mantis::meshcore::NodeType
    bool hasLocation = false;
    int32_t latE6 = 0, lonE6 = 0;  // degrees x 1e6
    uint32_t advertTime = 0;       // the node's clock in its last advert (Unix seconds)
    uint32_t lastMs = 0;           // when it was last heard (0 = only known from before a restart)
    int8_t rssi = 0, snr = 0;      // of its last advert
    uint8_t hops = 0;              // repeaters its last advert went through (flood)
    bool flood = true;             // its last advert came by flood (else direct, zero hop)
    uint8_t hashSize = 1;          // path hash size of that advert
    uint8_t pathN = 0;             // repeaters kept (at most kMaxPathKept)
    uint8_t path[kMaxPathKept * 3] = {};
    uint32_t adverts = 0;
};

// The state of a message we sent.
enum class Sent : uint8_t {
    None,       // a received message
    Queued,     // waiting for the radio (listen before talk, the duty cycle)
    OnAir,      // sent; a direct message waits for its ack
    Relayed,    // a channel message heard repeated by a repeater
    Delivered,  // a direct message acknowledged by its receiver
    Failed,     // no ack after three tries, or the radio refused it
};

struct ChatLine {
    uint8_t channel = 0;    // index into the channels (channel messages)
    uint32_t peer = 0;      // a direct message: the other node (the first 4 bytes of its key); 0 = channel
    bool mine = false;
    char sender[33] = "";
    char text[160] = "";
    char time[6] = "";
    int8_t rssi = 0, snr = 0;
    uint8_t hops = 0;
    Sent state = Sent::None;
    uint32_t id = 0;        // ours: the packet id we sent it with (to see it relayed, to match its ack)
    uint8_t relays = 0;
    int8_t ackRssi = 0;
    uint32_t seq = 0;       // increases with every line (for "new since" counts)
};

struct Channel {
    char name[24] = "";
    uint8_t key[32] = {};
    uint8_t keyLen = 0;
    uint8_t hash = 0;
    uint32_t messages = 0;
};

struct LogLine {
    uint32_t ms = 0;
    uint8_t type = 0;  // payload type
    uint8_t route = 0;
    uint8_t hops = 0;
    int8_t rssi = 0;
    char text[56] = "";
};

struct OtherChannel {  // group traffic on a channel whose key we do not have
    uint8_t hash = 0;
    uint32_t packets = 0;
};

void start();   // listen with the chosen preset and greet the neighbours (the screen opens)
void stop();
void poll();
bool running();
bool radioUp();

int presetIdx();
void setPreset(int i);  // kept on the device; restarts the receive
const char* presetName();

// ---- this node -----------------------------------------------------------------------------------
const uint8_t* myKey();          // 32 bytes (Ed25519 public key), nullptr if there is no identity
bool canTalk();                  // this build can sign (the display board)
const char* myName();
void setName(const char* name);  // advertised again at once (zero hop)
uint8_t locationMode();          // 0 = not shared, 1 = rounded (about 1 km), 2 = precise
void setLocationMode(uint8_t mode);
int txDbm();
void setTxDbm(int dbm);
void advert(bool flood);         // send our advert now: to the neighbours, or through the mesh

// ---- what was heard --------------------------------------------------------------------------------
uint32_t packets();       // MeshCore packets heard since start (each once, relays not counted again)
uint32_t decoded();       // of those, read: adverts, messages on a known channel, ours
uint32_t typeCount(uint8_t payloadType);
uint32_t notMeshCore();   // packets on the frequency that are not MeshCore framing

int nodeCount();
const Node& node(int i);  // sorted: most recently heard first
const Node* findNode(const uint8_t* keyPrefix, uint8_t len, bool* ambiguous = nullptr);
const Node* findPeer(uint32_t peer);   // by the first 4 bytes of its key
uint32_t peerOf(const Node& n);        // those 4 bytes
void nodeLabel(const Node& n, char* out, unsigned size);  // the name, else the key's first 4 bytes in hex
void peerLabel(uint32_t peer, char* out, unsigned size);
int32_t distanceM(const Node& n);  // from us (GPS), -1 without a fix or a position

// ---- chat ----------------------------------------------------------------------------------------
int chatCount();
const ChatLine& chat(int i);  // 0 = the oldest
// Sends text to channel `chan` (peer 0) or as a direct message to node `peer`. False when it cannot go:
// not running, no identity, empty or too long, the peer unknown, the queue full.
bool sendText(uint8_t chan, uint32_t peer, const char* text);

int channelCount();             // the public channel first
const Channel& channel(int i);
// Adds a channel: "#name" (the key is derived from the name) or "name key" (the key in hex or base64, 16
// or 32 bytes). False when the text is not one of those, the channel is already there or the list is full.
bool addChannel(const char* spec);
bool removeChannel(int i);      // not the public channel (0)

int logCount();
const LogLine& logLine(int i);  // 0 = the oldest
int otherCount();
const OtherChannel& other(int i);

uint32_t changes();

// Self-test hooks (console `meshcore selftest`): the pair key MeshCore derives from two Ed25519 keys.
bool pairSecretTest(const uint8_t seed[32], const uint8_t peerPub[32], uint8_t secret[32]);
bool publicFromSeedTest(const uint8_t seed[32], uint8_t pub[32]);

}  // namespace mantis::meshcoretool
