// Mantis - tool "gps": position and UTC time from a u-blox NEO-6M on a UART.
//
// Reads NMEA from the module's UART (the pins come from the board profile; the tool begins only on a
// board that has them, CapGps) and keeps the latest fix. The NMEA parsing is in lib/MantisCore
// (mantis_nmea), with host tests. The screen (gps_screen) only shows what this exposes. Used for
// wardriving (position with each scan) and as a time source. Guide: docs/tools/gps.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_nmea.h"

namespace mantis::gps {

void begin();                      // opens the UART if the board has GPS pins
void poll();                       // called every main-loop turn: reads bytes, updates the fix

bool begun();                      // the UART was opened
bool receiving();                  // bytes arrived from the module in the last ~2 s
bool everFixed();                  // a valid fix was seen at least once since start
uint32_t sinceFixMs();             // ms since the last valid fix (0 if never)
uint32_t sentences();              // NMEA sentences understood since start

const nmea::Fix& fix();            // the latest fix (check fix().valid)

// Sets the system clock and the real-time clock from the current fix's UTC time. The time zone is
// applied by core/clock when shown, so the status bar stays local. False if there is no valid fix.
bool syncClock();

// Power save (needs the TX pin wired, S3 -> module RX): sleep() puts the module into backup mode
// (UBX-RXM-PMREQ), the lowest-power state; wake() sends an edge to bring it back (it then reacquires
// over a few seconds). Used by the Power screen's power-off and by 'gps sleep' / 'gps wake'.
void sleep();
void wake();
bool asleep();

// Diagnostics (the 'gps raw' / 'gps baud' console commands). setBaud re-opens the UART at a new baud
// at runtime, to find a module that is not at the board's default. rawSample reads up to `cap` raw
// bytes over `ms` without parsing, so the hex shows whether the module speaks NMEA, UBX or garbage.
void setBaud(uint32_t baud);
int rawSample(uint8_t* buf, int cap, uint32_t ms);

}  // namespace mantis::gps
