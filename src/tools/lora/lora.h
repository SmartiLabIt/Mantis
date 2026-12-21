// Mantis - tool "lora": Semtech SX1262 long-range radio (Core1262-868M), on the ESP32-C5.
//
// This is the local implementation that runs on the C5 (where the radio is) and is driven from its
// console; the S3 drives it over the link with a screen. The first field tool is the 868 activity
// monitor: a passive continuous receive that samples the RSSI (and counts any LoRa frames demodulated
// at its SF/BW), so the user can see which band/channel is busy. Responsible use: licensed/ISM use,
// own mesh and passive detection only - no jamming, flooding or spoofing; respect the 868 duty cycle.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::loratool {

void begin();
bool detected();  // the SX1262 answered the startup self-probe

uint32_t freqHz();             // the current monitor frequency (default 868.3 MHz)
void setFreqHz(uint32_t hz);   // 150-960 MHz; retunes a running monitor

// The radio runs in one mode at a time (one SPI owner). monStart/sniffStart take the shared bus and
// bring the radio up for receive (calling the same one again retunes); monStop/sniffStop free the bus.
// poll() services whichever is running and must be called often (non-blocking, self-throttled). The
// *Running() flags reflect the state, including when the bus arbiter stopped it for another radio.
void monStart(uint32_t hz);
void monStop();
void sniffStart(uint32_t hz, uint8_t sf, uint8_t bw, uint8_t sync);  // bw is an SX126x LoRa BW code
void sniffStop();
void poll();
bool monRunning();
bool sniffRunning();

bool present();       // the SX1262 answered on SPI at the last start

// Monitor readings (valid while monRunning()).
int rssiNow();        // current instantaneous RSSI, dBm
int rssiFloor();      // rolling minimum (noise floor), dBm
int rssiPeak();       // rolling maximum (peak activity), dBm
int busyPct();        // share of recent samples above the floor, 0-100 (channel activity)
uint32_t packets();   // LoRa frames demodulated since the start (SF7/BW125)
int lastPktRssi();    // RSSI of the last demodulated packet, dBm
int lastPktSnr();     // SNR of the last demodulated packet, dB

// Sniffer readings (valid while sniffRunning()). sniffSeq() increments on each captured packet, so the
// link can stream a new one when it changes; sniffPkt()/sniffPktLen() are the last payload.
uint8_t sniffSf();
uint8_t sniffBw();
uint8_t sniffSync();
uint32_t sniffCount();
uint32_t sniffSeq();
const uint8_t* sniffPkt();
uint8_t sniffPktLen();
int sniffPktRssi();
int sniffPktSnr();
bool sniffPktCrcOk();

}  // namespace mantis::loratool
