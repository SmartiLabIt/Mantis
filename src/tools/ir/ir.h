// Mantis - tool "ir": infrared remote control (receive, replay, library).
//
// A 38 kHz receiver (VS1838B) on the board's ir.rx pin decodes a remote's bursts; a 940 nm LED on
// ir.tx replays them. This first cut exposes a live activity indicator (so the wiring can be checked
// by pointing any remote at the receiver); capture to SD, protocol decode, replay and a universal
// power-off sweep follow. The tool begins only on a board that has the IR pins (CapInfrared). The IR
// parts are on the S3's GPIOs (no SPI/I2C bus), so there is no bus contention.
// Guide: docs/tools/ir.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::ir {

void begin();            // one-time: configure the RX input and the TX output
void poll();             // sample the receiver for activity; non-blocking
bool begun();            // the board profile has IR pins

bool activity();         // an IR carrier was seen in the last ~400 ms (for the wiring indicator)
uint32_t bursts();       // IR marks (low pulses) counted since start - a rough "is it receiving" gauge

int8_t rxPin();          // the configured receiver pin
int8_t txPin();          // the configured emitter pin

}  // namespace mantis::ir
