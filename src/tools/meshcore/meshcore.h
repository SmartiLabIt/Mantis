// Mantis - tool "meshcore": a passive MeshCore detector and reader.
//
// It runs on the board with the display (the S3) and drives the SX1262 on the C5 over the link: it
// listens with a MeshCore radio preset (EU/UK Narrow by default: 869.618 MHz, SF8, 62.5 kHz, sync 0x12,
// 16-symbol preamble) and reads every packet's clear framing - route, payload type, the repeaters it went
// through. Adverts are in clear: each node's name, type (chat, repeater, room, sensor), position and public
// key fill the node list. Group messages are decrypted on the channels whose key is known - the public
// channel always, plus up to four more (a "#hashtag" channel, whose key comes from its name, or a private
// one with its key) - and shown in the chat. Direct messages, requests and logins stay encrypted between
// two nodes' keys: they appear in the traffic log with their source and destination hashes. Receive only.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::meshcoretool {

constexpr int kMaxNodes = 40;
constexpr int kMaxChat = 20;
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
    uint32_t lastMs = 0;           // when it was last heard
    int8_t rssi = 0, snr = 0;      // of its last advert
    uint8_t hops = 0;              // repeaters its last advert went through (flood)
    bool flood = true;             // its last advert came by flood (else direct, zero hop)
    uint8_t hashSize = 1;          // path hash size of that advert
    uint8_t pathN = 0;             // repeaters kept (at most kMaxPathKept)
    uint8_t path[kMaxPathKept * 3] = {};
    uint32_t adverts = 0;
};

struct ChatLine {
    uint8_t channel = 0;  // index into the channels
    char sender[33] = "";
    char text[160] = "";
    char time[6] = "";
    int8_t rssi = 0;
    uint8_t hops = 0;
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

void start();   // listen with the chosen preset (the screen opens)
void stop();
void poll();
bool running();
bool radioUp();

int presetIdx();
void setPreset(int i);  // kept on the device; restarts the receive
const char* presetName();

uint32_t packets();       // MeshCore packets heard since start (each once, relays not counted again)
uint32_t decoded();       // of those, read: adverts and group messages on a known channel
uint32_t typeCount(uint8_t payloadType);
uint32_t notMeshCore();   // packets on the frequency that are not MeshCore framing

int nodeCount();
const Node& node(int i);  // sorted: most recently heard first
const Node* findNode(const uint8_t* keyPrefix, uint8_t len, bool* ambiguous = nullptr);
void nodeLabel(const Node& n, char* out, unsigned size);  // the name, else the key's first 4 bytes in hex
int32_t distanceM(const Node& n);  // from us (GPS), -1 without a fix or a position

int chatCount();
const ChatLine& chat(int i);  // 0 = the oldest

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

}  // namespace mantis::meshcoretool
