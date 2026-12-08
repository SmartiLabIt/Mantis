// Mantis - tool "nrf24": 2.4 GHz activity view with an nRF24L01+.
//
// Sweeps the radio across its 126 channels (2400..2525 MHz), reads the Received Power Detector on
// each, and feeds the hits to the activity spectrum (lib/MantisCore mantis_nrf24, host-tested). The
// screen (nrf24_screen) draws it. The tool begins only on a board that has the nRF24 pins (CapNrf24);
// on Mantis that is the ESP32-C5. This is the carrier-activity scanner; the Mousejack detector is a
// separate tool. Guide: docs/tools/nrf24.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_nrf24.h"

namespace mantis::nrf24 {

void begin();                    // sets up SPI and the radio if the board has nRF24 pins
void poll();                     // called every main-loop turn: sweeps a few channels, non-blocking

bool begun();                    // the pins were present and SPI was set up
bool present();                  // the radio answered on SPI (register read-back matched)
uint32_t sweeps();               // full 126-channel sweeps completed since start

const Spectrum& spectrum();      // the live activity spectrum (0..255 per channel)

}  // namespace mantis::nrf24
