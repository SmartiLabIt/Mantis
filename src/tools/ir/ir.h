// Mantis - tool "ir": infrared remote control (receive, replay, library).
//
// A 3-pin 38 kHz demodulating IR receiver (VS1838B-compatible) on the board's ir.rx pin decodes a
// remote's bursts; a 940 nm LED (driven through a 2N2222 transistor off 5 V) on
// ir.tx replays them. It exposes a live activity indicator (so the wiring can be checked by pointing
// any remote at the receiver), learn/replay of a raw capture, an SD library of saved signals, and a
// universal power-off sweep (TV-B-Gone style). The tool begins only on a board that has the IR pins
// (CapInfrared). The IR parts are on the S3's GPIOs (no SPI/I2C bus), so there is no bus contention.
// Guide: docs/tools/ir.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::ir {

void begin();            // one-time: configure the RX input and the TX output
void poll();             // sample the receiver for activity; non-blocking
bool begun();            // the board profile has IR pins
// Whether a receiver is on the RX pin, for the Diagnostics screen. The receiver's output has its own
// pull-up: the line is pulled low for a few microseconds, then left floating, and with a receiver it is
// back high at once, while a bare pin stays low. A missing or unpowered receiver reads false. (The LED
// on the TX pin cannot be checked: nothing comes back from it.)
bool receiverResponds();

bool activity();         // an IR carrier was seen in the last ~400 ms (for the wiring indicator)
uint32_t bursts();       // IR marks (low pulses) counted since start - a rough "is it receiving" gauge

int8_t rxPin();          // the configured receiver pin
int8_t txPin();          // the configured emitter pin

// Learn: capture one remote press as a raw mark/space timing list (microseconds). Waits up to
// timeoutMs for a signal, then until a long gap ends it. Returns the number of edges captured (0 if
// nothing). The capture is kept for replay and for saving. Blocks - run it on the worker task.
int learn(uint32_t timeoutMs);
int captureLen();                 // edges in the last capture (0 = none)
const uint16_t* captureData();    // the raw durations (microseconds), captureLen() of them

// Replay the last (or a loaded) capture through the emitter LED, modulated at 38 kHz. Blocks for the
// length of the signal (tens of ms) - run it on the worker task. False if there is nothing to send.
bool transmit();

// Set the capture from outside (a signal loaded from the SD library), so transmit() sends it.
void setCapture(const uint16_t* durations, int len);
void clearCapture();  // drop the current capture (nothing left to send), e.g. to learn another button

// Save the current capture to a file in /mantis/ir (fills path); load one back into the capture so it
// can be replayed. The file is a small text format (frequency + the raw mark/space list). False if
// there is no card, nothing to save, or the file cannot be read.
bool saveCapture(char* path, size_t size);
bool saveCaptureAs(const char* name, char* path, size_t size);  // save under a chosen name (recognisable)
bool loadCapture(const char* path);

// Universal power-off (TV-B-Gone style): sweep a built-in table of common TV power codes through the
// emitter so TVs in range switch off. Blocks for a couple of seconds - run it on the worker task.
// Returns the number of codes sent. powerOffCodes() is the table size; powerOffProgress() is how many
// codes have been sent so far in a running sweep (for an on-screen progress read-out).
int powerOffSweep();
int powerOffCodes();
int powerOffProgress();

}  // namespace mantis::ir
