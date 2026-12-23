// Mantis - tool "meshtastic": a passive Meshtastic detector and reader for the public channel.
//
// It runs on the board with the display (the S3) and drives the SX1262 on the C5 over the link: it
// listens with a Meshtastic modem preset (LongFast by default: 869.525 MHz, SF11, 250 kHz, sync 0x2B,
// 16-symbol preamble, EU 868 band) and reads every packet's clear header - sender, destination, hops,
// channel hash. Packets of the default public channel (the preset's name with the well-known key "AQ==")
// are decrypted (AES-CTR) and read: node info (names, hardware, role), positions, device telemetry and
// the public chat. Packets of other channels stay unreadable without their key: they are counted per
// channel hash, and their senders still appear in the node list (the header is in clear). Receive only.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::meshtool {

constexpr int kMaxNodes = 40;
constexpr int kMaxChat = 20;
constexpr int kMaxChannels = 8;

struct Node {
    uint32_t num = 0;          // the node number (its id is "!" + 8 hex digits)
    char shortName[8] = "";
    char longName[40] = "";
    uint32_t hwModel = 0;
    uint32_t role = 0;
    bool hasUser = false;      // names known (a node info was read)
    uint32_t lastMs = 0;       // when it was last heard
    int8_t rssi = 0, snr = 0;  // of its last packet
    uint8_t hops = 0;          // relays its last packet took to reach us
    uint8_t channel = 0;       // the channel hash of its last packet
    bool readable = false;     // its last packet was on the public channel (decrypted)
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

struct ChatLine {
    uint32_t from = 0, to = 0;
    char text[200] = "";
    char time[6] = "";
    int8_t rssi = 0, snr = 0;
    uint8_t hops = 0;
};

struct ChannelSeen {
    uint8_t hash = 0;
    uint32_t packets = 0;
    uint32_t lastMs = 0;
};

void start();   // listen with the chosen preset (the screen opens)
void stop();
void poll();
bool running();
bool radioUp();

int presetIdx();
void setPreset(int i);     // 0 = LongFast; kept on the device; restarts the receive
const char* presetName();
uint32_t freqHz();         // 0 = this preset has no slot in the EU 868 band

uint32_t packets();        // heard since start
uint32_t readable();       // of those, decrypted (public channel)
uint32_t privatePkts();    // on other channels (unreadable)

int nodeCount();
const Node& node(int i);   // sorted: most recently heard first
const Node* findNode(uint32_t num);
void nodeLabel(const Node& n, char* out, unsigned size);  // the long name, else the short one, else "!xxxxxxxx"
int32_t distanceM(const Node& n);  // from us (GPS), -1 without a fix or a position

int chatCount();
const ChatLine& chat(int i);  // 0 = the oldest
int channelCount();
const ChannelSeen& channel(int i);
uint8_t publicHash();      // the hash of the public channel for the current preset

uint32_t changes();

}  // namespace mantis::meshtool
