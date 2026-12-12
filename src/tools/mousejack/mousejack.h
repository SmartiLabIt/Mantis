// Mantis - tool "mousejack": detect 2.4 GHz wireless mouse/keyboard dongles with an nRF24L01+.
//
// Puts the radio in promiscuous mode, hops the band and reads 32-byte candidates; a candidate is a
// real Enhanced ShockBurst packet only if its trailing CRC-16 checks out (lib/MantisCore
// mantis_mousejack, host-tested), which filters noise down to actual dongles. Validated packets go
// into a Registry the screen lists. This is a passive DETECTOR (it does not inject). The low-level
// SPI and the one-owner arbiter are shared with the 2.4 GHz scanner via drivers/nrf24_radio. Begins
// only on a board with nRF24 pins (CapNrf24). Guide: docs/tools/mousejack.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_mousejack.h"

namespace mantis::mousejack {

void begin();                    // one-time: sets up SPI and checks the radio is present
void start();                    // claims the radio and starts promiscuous capture
void stop();                     // stops capture and releases the radio
bool running();
void poll();                     // reads candidates and hops the band; non-blocking

bool begun();                    // the board has nRF24 pins and SPI was set up
bool present();                  // the radio answered on SPI
uint8_t channel();               // the channel currently listened on

const Registry& registry();      // the dongles seen

// Packet capture (the sniffer). When capturing is on, each validated packet is handed to the sink set
// by the link layer, which streams it to the master's SD card. On the C5 the link sets the sink and
// toggles capturing on a master command; the master writes the packets to /mantis/nrf24.
using PacketSink = void (*)(const uint8_t* buf, uint8_t channel, uint8_t payloadLen);
void setPacketSink(PacketSink sink);
void setCapturing(bool on);
bool capturing();

// MouseJack keystroke injection: transmit `text` as HID keyboard frames to the dongle at `addr` on
// `channel`. Works only on receivers that accept unencrypted keystrokes (the classic MouseJack flaw:
// many Logitech Unifying and some others). Best-effort, blind (no ack). On the master this forwards to
// the C5 (where the radio is); on the C5 it does the transmit. The detector is stopped for the burst.
void inject(const uint8_t addr[5], uint8_t channel, const char* text);

// Master side: load a device-table snapshot received from the C5 (where the radio is) over the link.
void ingestSnapshot(bool present, uint8_t channel, const Device* devs, int n);

}  // namespace mantis::mousejack
