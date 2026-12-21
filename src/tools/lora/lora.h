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

// 868 activity monitor: continuous RX + RSSI. monStart() takes the shared SPI bus and brings the radio
// up for receive (calling it again retunes to `hz`); monPoll() samples the RSSI and counts packets and
// must be called often (it is non-blocking and self-throttled); monStop() frees the bus. monRunning()
// reflects the state, including when the bus arbiter stopped it for another radio.
void monStart(uint32_t hz);
void monStop();
void monPoll();
bool monRunning();

// Monitor readings (valid while running).
bool present();       // the SX1262 answered on SPI at the last start
int rssiNow();        // current instantaneous RSSI, dBm
int rssiFloor();      // rolling minimum (noise floor), dBm
int rssiPeak();       // rolling maximum (peak activity), dBm
int busyPct();        // share of recent samples above the floor, 0-100 (channel activity)
uint32_t packets();   // LoRa frames demodulated since the start (SF7/BW125)
int lastPktRssi();    // RSSI of the last demodulated packet, dBm
int lastPktSnr();     // SNR of the last demodulated packet, dB

}  // namespace mantis::loratool
