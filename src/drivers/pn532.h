// Mantis - PN532 NFC reader over I2C (13.56 MHz, ISO14443A).
//
// The PN532 speaks a small framed protocol (preamble, length, checksums, a host/chip direction byte).
// This driver sends a command, reads the ACK, then picks up the response - on the IRQ line when it is
// wired (the chip pulls it low when a result is ready), otherwise by polling the status byte. It is
// used the stateful, non-blocking way: listen() arms a detection and returns at once; poll() checks
// the IRQ and reads a card only once one is in the field, so no busy polling of the bus. The tag-type
// logic is pure and lives in lib/MantisCore (mantis_nfc).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::pn532 {

// Probe and configure the reader: GetFirmwareVersion, then SAMConfig (normal mode). Returns false if
// the PN532 does not answer on the I2C bus. Uses the board profile's nfc.irq if set.
bool begin();

bool present();              // begin() got a firmware version back
uint32_t firmwareVersion();  // IC, Ver, Rev, Support packed big-endian (0 until begin succeeds)

// Arm a search for one ISO14443A (106 kbps type A) target. The reader then waits for a card and pulls
// IRQ low when one arrives. Returns false if the command could not be sent.
bool listen();

// Non-blocking. 1 and fills the fields when a listened-for card is ready; 0 if still waiting (IRQ not
// asserted); -1 on a read error. After a 1 or a -1, call listen() again to arm the next detection.
int poll(uint8_t uid[10], uint8_t& uidLen, uint8_t& sak, uint16_t& atqa);

// Convenience for the console: listen(), then wait up to timeoutMs for a card. True if one was read.
bool readTargetA(uint8_t uid[10], uint8_t& uidLen, uint8_t& sak, uint16_t& atqa, uint32_t timeoutMs);

}  // namespace mantis::pn532
