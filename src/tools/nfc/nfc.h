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

}  // namespace mantis::nfc
