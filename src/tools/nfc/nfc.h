// Mantis - tool "nfc": read 13.56 MHz contactless tags with a PN532.
//
// Reads an ISO14443A target's UID and names its type (MIFARE Classic, Ultralight/NTAG, DESFire and
// other smartcards) from its SAK/ATQA. The reader is on the S3's I2C bus and signals a tag on its IRQ
// line, so the scan is event-driven, not polled. Begins only on a board where the PN532 answered
// (CapNfc). The low-level reader is src/drivers/pn532; the type logic is lib/MantisCore (mantis_nfc).
// Guide: docs/tools/nfc.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_nfc.h"  // tagTypeName, formatUid

namespace mantis::nfc {

// One contactless tag seen, deduped by UID.
struct Card {
    uint8_t uid[10];
    uint8_t uidLen;
    uint8_t sak;    // SEL_RES
    uint16_t atqa;  // SENS_RES
    uint16_t count;  // times it entered the field
};

void begin();        // one-time: probe and configure the PN532
void start();        // arm the IRQ-driven scan (the screen calls this on enter)
void stop();         // stop the scan
bool running();
void poll();         // picks up a tag when the IRQ fires; non-blocking

bool begun();        // a PN532 answered on the I2C bus
int count();         // distinct tags seen since the last reset
const Card& at(int i);
const Card* last();  // the most recent tag, or null

// Console/one-shot: arm, wait up to timeoutMs for a tag, record and return it. For the nfc command.
bool readOnce(Card& out, uint32_t timeoutMs);

// Dump the presented tag's data to the SD card: a MIFARE Classic read with the default keys, or an
// Ultralight/NTAG page read. Waits up to timeoutMs for a tag. Fills path and the byte counts.
enum class DumpResult { NoTag, Empty, NoSd, Saved };
DumpResult dumpToSd(char* path, size_t pathSize, int& bytes, int& readable, uint32_t timeoutMs);

// The bytes of the last dump, for the on-screen hex/ASCII view. dumpData() is valid for dumpLen()
// bytes; dumpLen() is 0 until the first dump of the session. dumpIsClassic() marks a 16-byte-block
// (MIFARE Classic) layout, so the view can label sectors and the key trailer.
const uint8_t* dumpData();
int dumpLen();
bool dumpIsClassic();

}  // namespace mantis::nfc
