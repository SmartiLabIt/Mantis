// Mantis - tool "loraband": the LoRa Waterfall. The SX1262 on the C5 steps over the bins of a span - a
// region's band, or a zoom into it - reading the RSSI at each, and sends a row a second: the strongest
// reading per bin over the sweeps of that second. This tool keeps the rows (a couple of minutes), the
// strongest reading per bin since the start (max hold), the noise floor, and how many rows had each bin
// 10 dB or more over the floor; it records the rows to a CSV on the SD card on demand. It shows where on the
// band something transmits - any modulation, any network, known or not - not what it is: the Monitor and
// the Sniffer go on from a frequency.
//
// It runs on the board with the display (the S3) and drives the C5 over the link. Receive only.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "mantis_lora_band.h"

namespace mantis::lorabandtool {

constexpr int kRows = 160;           // rows kept, one a second
constexpr uint16_t kRowMs = 1000;
constexpr int kHotDb = 10;           // a bin this far over the floor counts as busy in a row

void start();  // the sweep of the current span (the screen opens)
void stop();
void poll();
bool running();
bool radioUp();  // rows are coming

uint8_t plan();               // the region (mantis_lora_scan plans), kept on the device
void setPlan(uint8_t p);      // its whole band; clears the rows
const loraband::Span& span();  // what is swept now
const loraband::Span& fullSpan();
const loraband::Grid& grid();
bool zoomed();
bool canZoomIn();
void zoomIn(uint32_t centerHz);  // a quarter of the width around it; clears the rows
void zoomOut();                  // back to the whole band

int rowCount();
const int8_t* row(int age);  // 0 = the newest; dBm per bin, loraband::kNone = no reading
const int8_t* maxHold();
int floorDbm();              // the noise floor, loraband::kNone until the first row
uint32_t rows();             // rows received since the start or the last change
uint8_t lastSweeps();        // sweeps in the last row
uint16_t hits(int bin);      // rows with this bin kHotDb or more over the floor
int peaks(loraband::Peak* out, int cap);  // the signals of the max hold, kHotDb over the floor

bool recording();
bool startRec();  // /mantis/lora/band-<date>-<time>.csv; false without an SD card
void stopRec();
const char* recPath();
uint32_t recRows();

void clear();
uint32_t changes();

}  // namespace mantis::lorabandtool
