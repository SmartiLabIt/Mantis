// Mantis - NFC tag identification from an ISO14443A target's SAK and ATQA.
//
// Pure C++, no hardware. A 13.56 MHz contactless target answers an anticollision with ATQA (SENS_RES)
// and SAK (SEL_RES); together they name the card family (MIFARE Classic, Ultralight/NTAG, DESFire or
// another ISO 14443-4 smartcard). This maps them to a human name and formats the UID. The reader
// (src/drivers/pn532) gets the bytes off the wire; the host tests check this logic (test/test_nfc).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::nfc {

// A human name for the tag from its SAK (SEL_RES) and ATQA (SENS_RES). Never returns null.
const char* tagTypeName(uint8_t sak, uint16_t atqa);

// "AA:BB:CC:DD" of the first `len` UID bytes (len clamped to 10) into buf (needs up to 31 chars).
void formatUid(const uint8_t* uid, uint8_t len, char* buf, size_t size);

// Decode the first NDEF URI or Text record in a tag's data area (an Ultralight/NTAG dump from page 4
// on, i.e. dumpData()+16). Writes a readable string ("https://example.com" or the text) into out.
// Returns true if a URI or Text record was found and decoded.
bool ndefDecode(const uint8_t* data, int len, char* out, size_t outSize);

// Build an NDEF message (a single URI or Text record, wrapped in the message TLV with a terminator)
// into buf for writing to an Ultralight/NTAG data area. Returns the byte count, or 0 if it does not
// fit. `uri` picks the shortest known prefix (https://www., https://, http://, tel:, mailto:).
int ndefBuildUri(const char* uri, uint8_t* buf, int bufSize);
int ndefBuildText(const char* text, uint8_t* buf, int bufSize);

}  // namespace mantis::nfc
