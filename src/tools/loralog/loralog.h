// Mantis - tool "loralog": the LoRa Logger. Records LoRa activity with the GPS position to a CSV on the
// SD card - the wardriving model applied to the 868 MHz band - so a walk or a drive maps where a network
// is heard and how strongly.
//
// It runs on the board with the SD card and the GPS (the S3). The SX1262 is on the C5, driven over the
// link; the Logger screen keeps the receive running and this tool writes what arrives:
//  - an "activity" row every 2 s: RSSI now / floor / peak, busy %, and in Auto mode the SFs in use and
//    the readable ones;
//  - a "packet" row for every packet received on a fixed SF, with its whole payload.
// Each row carries the UTC time and the position (empty with no GPS fix, and left out inside the GPS
// exclusion zones, tools/gps/zones.h). While it logs, the device does not stand by. Receive only.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::loralog {

// Opens a new CSV, /mantis/lora/log-<date>-<time>.csv, for the receive the screen runs on (hz, sf:
// 0 = Auto or 7-12, BW 125 kHz, sync word) and starts writing. False with no SD card, or when the file
// cannot be created (also on a board whose LoRa radio is not on the link).
bool start(uint32_t hz, uint8_t sf, uint8_t sync);
void stop();           // flushes and closes the file
bool running();
void poll();           // writes the activity rows; called every main-loop turn

const char* path();    // the CSV path (empty until started)
uint32_t activityRows();
uint32_t packetRows();
uint32_t elapsedS();   // seconds since start
bool positioned();     // the last row carried a position (a GPS fix outside the exclusion zones)
bool inExclusion();    // the last fix was inside a GPS exclusion zone: the position is left out

}  // namespace mantis::loralog
