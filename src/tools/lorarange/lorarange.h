// Mantis - tool "lorarange": LoRa Range test, ping and echo between Mantis units, a field tool.
//
// It runs on the board with the display (the S3) and drives the SX1262 on the C5 over the link, on the
// Messaging channel (its frequency, name and key: the frames are the Messaging ones, encrypted the same
// way) at the spreading factor chosen here. While the screen is open every unit answers the pings it
// hears with a pong that says how it heard them (RSSI, SNR). The unit you carry sends the pings: Start
// sends one every intervalMs() - the spacing the ETSI duty cycle of the band allows for this SF - and for
// each one shows the outcome, the signal both ways (how they heard you, how you hear them), the reply
// time and the distance: between the two units when both have a GPS fix (the pong carries the answering
// unit's position, unless it is inside one of its exclusion zones), else from where Start was pressed.
// Each ping is a row of /mantis/lora/range-<date>-<time>.csv (the position left out inside the GPS
// exclusion zones). The device does not stand by while pinging. Own devices only.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::rangetest {

enum class Result : uint8_t { Pending, Ok, Lost, NoAirtime, Failed };

struct Ping {
    uint16_t seq = 0;
    Result result = Result::Pending;
    int8_t rssiUp = 0, snrUp = 0;      // how the other unit heard our ping
    int8_t rssiDown = 0, snrDown = 0;  // how we heard its pong
    uint32_t replyMs = 0;              // from the end of our ping to its pong
    int32_t distM = -1;                // metres, -1 = unknown (no fix)
    bool betweenUnits = false;         // distM is between the two units (both had a fix), not from the start
};

constexpr int kHistory = 40;

void start();   // receive on the channel and answer pings (the screen opens)
void stop();    // the screen closes
void poll();
bool running();

void setPinging(bool on);  // Start / Stop of the pings, with the CSV log
bool pinging();
uint8_t sf();
void setSf(uint8_t sf);    // 7-12, kept on the device; not while pinging
uint32_t intervalMs();     // the spacing of the pings for this SF and band
uint32_t nextInMs();       // until the next ping

uint16_t sent();           // pings sent since Start
uint16_t replied();        // of those, answered
int historyCount();        // the last pings (<= kHistory), 0 = oldest
const Ping& history(int i);
int32_t distanceM();       // now, from the start point; -1 without a fix or a start point
const char* logPath();     // the CSV being written ("" if none)

uint16_t heard();          // pings heard from other units (we answer them)
uint32_t heardMs();        // when the last one arrived (0 = never)
int8_t heardRssi();
int8_t heardSnr();
uint32_t heardFrom();      // its sender's id

uint32_t changes();        // increments whenever something shown changes
const char* resultText(Result r);

}  // namespace mantis::rangetest
