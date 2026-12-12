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
// On success the tag stays selected (logical target 1), ready for the data-exchange calls below.
bool readTargetA(uint8_t uid[10], uint8_t& uidLen, uint8_t& sak, uint16_t& atqa, uint32_t timeoutMs);

// Data exchange with the selected tag, for dumping. Authenticate a MIFARE Classic sector with a
// 6-byte key (A, or B when keyB) before reading its blocks; read16 reads one 16-byte MIFARE Classic
// block, or four Ultralight/NTAG pages, at `addr`. False on any error or if no tag is selected.
bool mifareAuth(uint8_t block, bool keyB, const uint8_t key[6], const uint8_t* uid, uint8_t uidLen);
bool read16(uint8_t addr, uint8_t out[16]);

// Write a 16-byte MIFARE Classic block (the sector must be authenticated first). False on any error
// (a read-only block such as the manufacturer block, or a wrong key) - the card is left untouched.
bool mifareWrite(uint8_t block, const uint8_t data[16]);

// Write a 4-byte Ultralight/NTAG page (no authentication). False on any error (a locked or read-only
// page). Used to write an NDEF message page by page.
bool ntagWrite(uint8_t page, const uint8_t data[4]);

// NTAG password authentication (PWD_AUTH, 0x1B): true if `pwd` (4 bytes) is correct. The target stays
// authenticated for the following reads/writes, so a password-protected tag can be reconfigured.
bool pwdAuth(const uint8_t pwd[4]);

// Act as an ISO14443A target (card) presenting `uid` to an external reader. Blocks up to timeoutMs
// for a reader to activate us; true if one did. Best-effort: the PN532 presents only the UID (3 of its
// bytes as NFCID1), with no MIFARE data or authentication, so it suits UID-only readers. After this
// the reader is in target mode - call begin() again to read tags.
bool emulateUid(const uint8_t* uid, uint8_t uidLen, uint32_t timeoutMs);

// Non-blocking card emulation, so the device can present a UID continuously (with a Stop control)
// instead of a short blocking window. emulateStart arms the PN532 as a target presenting `uid` and
// returns at once; emulatePoll checks, without blocking, whether a reader has activated us: 1 (then
// serve its commands with tgGetData/tgSetData, or just re-arm for a UID-only read), 0 while still
// waiting, -1 on a stray frame. On a 1 it fills firstCmd with the reader's first command (its length
// in firstLen). Call begin() to return to reader mode when done.
bool emulateStart(const uint8_t* uid, uint8_t uidLen);
int emulatePoll(uint8_t* firstCmd, uint8_t maxCmd, uint8_t& firstLen);

// Target-mode data exchange, used in a tight loop after emulatePoll() reports a reader, to answer its
// commands from a dump (full NTAG/Ultralight emulation). tgGetData waits up to timeoutMs for the
// reader's next command (false on timeout/no reader); tgSetData sends our response bytes.
bool tgGetData(uint8_t* out, uint8_t maxOut, uint8_t& outLen, uint32_t timeoutMs);
bool tgSetData(const uint8_t* data, uint8_t len);

}  // namespace mantis::pn532
