// Mantis - tool "nrf24": 2.4 GHz activity view with an nRF24L01+.
//
// Sweeps the radio across its 126 channels (2400..2525 MHz), reads the Received Power Detector on
// each, and feeds the hits to the activity spectrum (lib/MantisCore mantis_nrf24, host-tested). The
// screen (nrf24_screen) draws it and drives start()/stop() on enter/leave, so the radio is swept only
// while the screen is open (and the shared driver's arbiter keeps it off while Mousejack has it). The
// tool begins only on a board that has the nRF24 pins (CapNrf24); on Mantis that is the ESP32-C5.
// Guide: docs/tools/nrf24.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_nrf24.h"

namespace mantis::nrf24 {

void begin();                    // one-time: sets up SPI and checks the radio is present
void start();                    // claims the radio and starts sweeping
void stop();                     // stops sweeping and releases the radio
bool running();
void poll();                     // sweeps a few channels per call while running; non-blocking

bool begun();                    // the board has nRF24 pins and SPI was set up
bool present();                  // the radio answered on SPI
uint32_t sweeps();               // full 126-channel sweeps completed since the last start()

const Spectrum& spectrum();      // the live activity spectrum (0..255 per channel)

// Master side: load a spectrum snapshot received from the C5 (where the radio is) over the link.
void ingestSnapshot(bool present, uint32_t sweeps, const uint8_t levels[kChannels]);

}  // namespace mantis::nrf24
