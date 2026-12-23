// Mantis - tool "loramsg": LoRa Messaging, short text between Mantis units on a private channel (off-grid).
//
// It runs on the board with the display (the S3) and drives the SX1262 on the C5 over the link: the
// receive runs on the channel's frequency at SF9 / 125 kHz with the private sync word 0x12, and each
// message goes out as one LoRa packet (lib/MantisCore mantis_loramsg) whose body is encrypted and
// authenticated with AES-128-GCM under the channel key - the channel name plus an optional passphrase,
// hashed with SHA-256. Units on the same channel, key and frequency read each other; anyone else sees an
// unreadable frame. A unit that receives a message answers with a short acknowledgement, so the sender
// sees it delivered (with the signal of the reply); with none after a few seconds it sends it once more,
// then marks it "no reply". The C5 keeps the ETSI duty cycle (1 % of an hour on most of 868 MHz) and
// refuses a send that does not fit. The messages are kept in memory (the last 30) and appended to
// /mantis/lora/chat-<date>.txt on the SD card. Own devices only.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "mantis_loramsg.h"

namespace mantis::messaging {

constexpr int kMaxMessages = 30;
constexpr int8_t kTxDbm = 14;  // 25 mW, the limit on most of 868 MHz (the C5 caps it per sub-band anyway)
constexpr uint8_t kSf = 9;
constexpr uint8_t kSync = 0x12;

enum class State : uint8_t {
    Received,   // someone else's message
    Sending,    // ours, handed to the radio
    Waiting,    // ours, sent, waiting for an acknowledgement
    Delivered,  // ours, at least one unit acknowledged it
    NoReply,    // ours, sent twice, nobody acknowledged it
    DutyCycle,  // ours, refused: no airtime left this hour (waitMs says how long)
    Failed,     // ours, the radio did not send it
};

struct Message {
    State state = State::Received;
    char name[16] = "";   // the sender's name ("" for ours)
    char text[151] = "";
    char time[6] = "";    // "HH:MM" local, or "" while the clock is not set
    int8_t rssi = 0;      // received: its signal; delivered: the best acknowledgement's
    int8_t snr = 0;
    uint8_t acks = 0;     // ours: acknowledgements received
    uint32_t waitMs = 0;  // ours, DutyCycle: how long until it would fit
};

struct Settings {
    char name[16] = "";     // this unit's name, sent with each message
    char channel[16] = "";  // the channel name
    char key[33] = "";      // the passphrase ("" = none: the channel name alone makes the key)
    uint8_t freqIdx = 2;    // index into freqCount() presets
};

int freqCount();
uint32_t freqAt(int i);  // Hz

void start();   // load the settings, start the receive on the channel, listen for packets
void stop();
void poll();    // the send / acknowledgement state machine; call every loop turn
bool running();

// Send a message on the channel. False if it is empty, too long, or a message is still being sent.
bool send(const char* text);
bool sending();  // a message of ours is still in flight (sending or waiting for its acknowledgement)

int count();                   // messages kept
const Message& at(int i);      // i = 0 is the oldest
uint32_t changes();            // increments whenever the list or a message state changes

const Settings& settings();
void setName(const char* name);
void setChannel(const char* channel, const char* key);
void setFreqIdx(int i);        // restarts the receive on the new frequency
uint32_t nodeId();             // this unit's random id on the air

uint32_t dutyUsedMs();         // from the C5: transmit airtime in the last hour, and what the band allows
uint32_t dutyBudgetMs();
bool radioUp();                // the C5's receive is answering

const char* stateText(State s);

// The channel's frame encryption, for the other LoRa tools that work on the Messaging channel (the Range
// test): seal a frame of `type` from this unit, or check and open one (false: not ours, another key, or
// forged).
size_t sealFrame(uint8_t type, uint32_t nonce, const uint8_t* plain, size_t plen, uint8_t* out);
bool unsealFrame(const uint8_t* in, size_t len, ::mantis::loramsg::Header& h, uint8_t* plain, size_t& plen);

}  // namespace mantis::messaging
