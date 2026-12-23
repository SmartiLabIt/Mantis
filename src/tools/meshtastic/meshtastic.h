// Mantis - tool "meshtastic": a Meshtastic node - it reads the mesh and takes part in it.
//
// It runs on the board with the display (the S3) and drives the SX1262 on the C5 over the link: it
// listens with a Meshtastic modem preset (LongFast by default: 869.525 MHz, SF11, 250 kHz, sync 0x2B,
// 16-symbol preamble, EU 868 band) and reads every packet's clear header - sender, destination, hops,
// channel hash. Packets of the channels it knows - the preset's public channel and up to three of your
// own, each a name and a key - are decrypted (AES-CTR) and read: node info (names, hardware, role, public
// key), positions, device telemetry and the chat. Packets of other channels are counted per channel
// hash, and their senders still appear in the node list (the header is in clear).
//
// It is a node of its own too, as a handheld that never relays: a node number, a long and a short name
// and a Curve25519 key pair, kept on the device; it announces itself (node info) when it starts and
// every three hours, answers node-info requests, can share its position (off by default, rounded or
// precise, never from inside a GPS exclusion zone), sends text to a channel and direct messages to a
// node - encrypted with the pair's key (AES-256-CCM) once that node's key is known, acknowledged by the
// receiver, sent again twice if no ack comes - and acknowledges the direct messages it receives. Every
// send goes through the C5, which listens before talking and keeps the band's duty cycle.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::meshtool {

constexpr int kMaxNodes = 40;
constexpr int kMaxChat = 40;
constexpr int kMaxChannels = 4;  // the public channel of the preset + 3 of your own
constexpr int kMaxSeen = 8;      // other channels counted by hash

struct Node {
    uint32_t num = 0;          // the node number (its id is "!" + 8 hex digits)
    char shortName[8] = "";
    char longName[40] = "";
    uint32_t hwModel = 0;
    uint32_t role = 0;
    bool hasUser = false;      // names known (a node info was read)
    bool hasKey = false;       // its public key is known: direct messages can be sent to it
    uint8_t publicKey[32] = {};
    uint32_t lastMs = 0;       // when it was last heard
    int8_t rssi = 0, snr = 0;  // of its last packet
    uint8_t hops = 0;          // relays its last packet took to reach us
    uint8_t channel = 0;       // the channel hash of its last packet
    bool readable = false;     // its last packet was on a channel we know (decrypted)
    uint32_t packets = 0;
    uint32_t lastPort = 0;
    bool hasPos = false;
    int32_t latI = 0, lonI = 0, alt = 0;  // 1e-7 degrees, metres
    uint32_t precisionBits = 0;
    bool hasMetrics = false;
    uint32_t battery = 0;      // percent, 101 = external power
    float voltage = 0, channelUtil = 0, airUtilTx = 0;
    uint32_t uptime = 0;
};

// The state of a message we sent.
enum class Sent : uint8_t {
    None,       // a received message
    Queued,     // waiting for the radio (listen before talk, the duty cycle)
    OnAir,      // sent; a direct message waits for its ack
    Relayed,    // a channel message heard repeated by another node
    Delivered,  // a direct message acknowledged by its receiver
    Failed,     // no ack after three tries, or the radio refused it
    NoKey,      // the receiver's key is not known yet: asked for it, send again later
};

struct ChatLine {
    uint32_t from = 0;     // sender (our own number for ours)
    uint32_t peer = 0;     // the other node of a direct message; 0 = a channel message
    uint8_t channel = 0;   // the channel index (channel messages)
    bool mine = false;
    char text[200] = "";
    char time[6] = "";
    int8_t rssi = 0, snr = 0;
    uint8_t hops = 0;
    Sent state = Sent::None;
    uint32_t id = 0;       // packet id
    uint8_t relays = 0;    // ours: how many times we heard it repeated
    int8_t ackRssi = 0;    // ours: the signal of the ack
    uint32_t seq = 0;      // increases with every line (for "new since" counts)
};

struct Channel {
    char name[12] = "";    // "" for the public channel = the preset's name
    uint8_t key[32] = {};
    uint8_t keyLen = 0;    // 0 = not encrypted
    uint8_t hash = 0;
    uint32_t messages = 0;
};

struct ChannelSeen {
    uint8_t hash = 0;
    uint32_t packets = 0;
    uint32_t lastMs = 0;
};

void start();   // listen with the chosen preset and announce ourselves (the screen opens)
void stop();
void poll();
bool running();
bool radioUp();

int presetIdx();
void setPreset(int i);     // 0 = LongFast; kept on the device; restarts the receive
const char* presetName();
uint32_t freqHz();         // 0 = this preset has no slot in the EU 868 band

// ---- this node -----------------------------------------------------------------------------------
uint32_t myNum();
const char* myLongName();
const char* myShortName();
void setNames(const char* longName, const char* shortName);  // announced again at once
uint8_t positionBits();    // 0 = position not shared, 13 = rounded (about 3 km), 32 = precise
void setPositionBits(uint8_t bits);
int txDbm();
void setTxDbm(int dbm);    // 2-22; the C5 also caps it to the sub-band's limit
void announce();           // send our node info now
const uint8_t* myPublicKey();  // 32 bytes, nullptr if the key pair could not be made

// ---- channels: 0 = the preset's public channel ---------------------------------------------------
int channelCount();
const Channel& channel(int i);
const char* channelName(int i);  // the name, or the preset's for the public channel
// Adds a channel: "name" (the default key) or "name key" (hex or base64: 1, 16 or 32 bytes). False if
// the text is not that, the channel is already there or the list is full.
bool addChannel(const char* spec);
bool removeChannel(int i);       // not the public channel (0)

// ---- what was heard --------------------------------------------------------------------------------
uint32_t packets();        // heard since start
uint32_t readable();       // of those, decrypted
uint32_t privatePkts();    // on channels we do not know (unreadable)
int nodeCount();
const Node& node(int i);   // sorted: most recently heard first
const Node* findNode(uint32_t num);
void nodeLabel(const Node& n, char* out, unsigned size);  // the long name, else the short one, else "!xxxxxxxx"
void numLabel(uint32_t num, char* out, unsigned size);    // the same for a node number
int32_t distanceM(const Node& n);  // from us (GPS), -1 without a fix or a position
int seenCount();
const ChannelSeen& seen(int i);

// ---- chat ----------------------------------------------------------------------------------------
int chatCount();
const ChatLine& chat(int i);  // 0 = the oldest
// Sends text to channel `chan` (peer 0) or as a direct message to node `peer`. False when it cannot go:
// not running, empty or too long, the queue full.
bool sendText(uint8_t chan, uint32_t peer, const char* text);
void requestKey(uint32_t peer);  // send it our node info asking for its own (to learn its key)
bool keyKnown(uint32_t num);     // its key is known (heard, or kept from before)

uint32_t changes();

// The latest packets heard, oldest first (console `mesh log`): header fields and what became of each.
int logCount();
bool logEntry(int i, uint32_t& ageMs, uint32_t& from, uint32_t& dest, uint32_t& id, uint8_t& channel, uint8_t& len,
              uint8_t& hops, int8_t& rssi, const char*& what);

// Self-test hooks (console `mesh selftest`): the crypto of the direct messages.
bool x25519TestPublic(const uint8_t priv[32], uint8_t pub[32]);
bool x25519TestShared(const uint8_t priv[32], const uint8_t peer[32], uint8_t shared[32]);
bool pkiTestDecrypt(const uint8_t key[32], uint32_t from, uint32_t id, const uint8_t* in, size_t len, uint8_t* out);

}  // namespace mantis::meshtool
