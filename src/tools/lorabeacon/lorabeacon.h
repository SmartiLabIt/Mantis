// Mantis - tool "lorabeacon": the LoRa test Beacon, one way. A unit sends a beacon at a fixed interval -
// a sequence number, the interval, the power and SF it was sent with, its name and, when it shares it and
// has a GPS fix outside its exclusion zones, its position - and every unit with the screen open hears the
// beacons of the others: how many arrived of those sent (the sequence numbers tell the missed ones), the
// signal, the distance. Leave one unit sending at a fixed place and carry another: the Rec button writes
// each beacon heard, with where it was heard, to a CSV on the SD card - a map of the beacon's coverage.
// Unlike the Range test, nothing is answered: the sender does not need to hear anything back.
//
// It runs on the board with the display (the S3) and drives the SX1262 on the C5 over the link, on the
// Messaging channel (its frequency, name and key: the frames are the Messaging ones, encrypted the same
// way) at the SF set here. Every send keeps the band's duty cycle; the device does not stand by while it
// sends or records. Own devices only.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::lorabeacon {

constexpr int kMaxSenders = 6;

// A unit heard sending beacons.
struct Sender {
    uint32_t id = 0;
    char name[16] = "";
    uint16_t firstSeq = 0, lastSeq = 0;  // since it was first heard (or restarted)
    uint32_t got = 0;                    // beacons received in that run
    uint16_t restarts = 0;               // its sequence went back: it was restarted
    int8_t lastRssi = 0, lastSnr = 0;
    int8_t minRssi = 0, maxRssi = 0;
    int32_t rssiSum = 0;
    uint16_t intervalS = 0;              // what it says of itself
    int8_t dbm = 0;
    uint8_t sf = 0;
    bool hasPos = false;                 // it shared its position
    int32_t distM = -1;                  // between the two units, -1 = unknown
    uint32_t lastMs = 0;
    uint32_t expected() const { return got ? static_cast<uint32_t>(static_cast<uint16_t>(lastSeq - firstSeq)) + 1 : 0; }
    uint32_t missed() const { return expected() > got ? expected() - got : 0; }
};

void start();  // listen on the channel (the screen opens)
void stop();
void poll();
bool running();
bool radioUp();

// Sending.
void setSending(bool on);
bool sending();
uint32_t intervalMs();     // the spacing in use: the one set, never under what the duty cycle allows
uint32_t nextInMs();
uint16_t seq();            // the last beacon sent
uint32_t sentCount();      // on the air since Send
uint32_t notSent();        // refused (duty cycle) or failed
int8_t effectiveDbm();     // the power set, capped to the sub-band's limit

// Settings, kept on the device; not while sending.
uint8_t sf();
void setSf(uint8_t sf);            // 7-12
int8_t dbm();
void cycleDbm();                   // 2, 8, 14, 20 dBm
uint16_t everyS();                 // 0 = Auto (as often as the duty cycle allows)
void cycleEvery();                 // Auto, 10 s, 30 s, 1 min, 5 min
bool sharePos();
void setSharePos(bool on);

// Listening.
int senderCount();         // most recently heard first
const Sender& sender(int i);
const Sender* findSender(uint32_t id);
uint32_t heard();          // beacons received, all units
uint32_t crcErrors();      // frames at this SF and sync word whose CRC failed

// The CSV of the beacons heard.
bool recording();
bool startRec();           // /mantis/lora/beacon-<date>-<time>.csv; false without an SD card
void stopRec();
const char* recPath();
uint32_t recRows();

uint32_t changes();

}  // namespace mantis::lorabeacon
