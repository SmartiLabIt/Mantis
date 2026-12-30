// Mantis - tool "subghz": sub-GHz (CC1101) receiver, OOK capture and replay of YOUR OWN remotes.
//
// The radio is on the ESP32-C5 (the CC1101 shares the C5's FSPI bus with the W5500 and the nRF24). This
// is the local implementation that runs on the C5 and is driven from its console; the S3 drives it over
// the link with a screen once the module is validated on the bench. The OOK decode/encode of the common
// fixed-code families (EV1527 / PT2262) is in lib/MantisCore (mantis_subghz). Responsible use: your own
// remotes only (gate, garage, doorbell) - see docs/responsible-use.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::subghztool {

// A captured OOK frame (with repeats) as raw mark/space microseconds. A gate remote filled the 512 of
// before 0.1.7 (510 edges); the C5 keeps two such buffers in its internal RAM (the receive interrupt writes
// one), 8 KB.
constexpr int kMaxEdges = 2048;

void begin();
bool begun();
bool present();     // the CC1101 answered on SPI (a sane VERSION read-back)
uint8_t version();  // the CC1101 VERSION byte (0 until probed)

uint32_t freqHz();              // the current carrier (default 433.92 MHz)
void setFreqHz(uint32_t hz);    // 300-928 MHz; clamped to the CC1101's ranges

int rssiDbm();  // enter RX at the current frequency and read the signal strength (dBm)

// Sweep the common Sub-GHz frequencies, reading RSSI at each, then restore the previous frequency.
// Fills freqsOut/rssiOut (up to maxN) and returns the count. For the Frequency analyzer: hold a remote
// down while sweeping and the band it transmits on reads strongest. Takes a few tens of milliseconds.
int scan(uint32_t* freqsOut, int8_t* rssiOut, int maxN);

// Capture one OOK transmission on GDO0 as a raw mark/space list (drops the idle lead-in, stops on a long
// gap or after `ms`). Returns the number of edges captured (0 = nothing heard).
int learn(uint32_t ms);

// Best-effort decode of the last capture as an EV1527 / PT2262 fixed code. False if it is not one.
bool decodeLast(uint32_t& code, int& bits);

bool transmit();                             // replay the last capture (raw), a few times
bool transmitCode(uint32_t code, int bits);  // encode a fixed code and transmit it

int captureLen();
const uint16_t* captureData();
void clearCapture();

// Load edges into the capture buffer (for replaying a saved signal that the master streams back over
// the link). offset 0 starts a fresh capture; later chunks append. Grows the capture length to fit.
void loadCapture(int offset, const uint16_t* edges, int n);

}  // namespace mantis::subghztool
