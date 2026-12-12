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
bool ensureBegun();  // re-probe the reader if the boot probe missed; true once it answers
int count();         // distinct tags seen since the last reset
const Card& at(int i);
const Card* last();  // the most recent tag, or null

// Console/one-shot: arm, wait up to timeoutMs for a tag, record and return it. For the nfc command.
bool readOnce(Card& out, uint32_t timeoutMs);

// Dump the presented tag's data to the SD card: a MIFARE Classic read with the default keys, or an
// Ultralight/NTAG page read. Waits up to timeoutMs for a tag. Fills path and the byte counts.
enum class DumpResult { NoTag, Empty, NoSd, Saved };
DumpResult dumpToSd(char* path, size_t pathSize, int& bytes, int& readable, uint32_t timeoutMs);

// Write the last dump onto a presented writable MIFARE Classic (a blank or "magic" card): it copies
// each sector's data blocks where the target still has the default key, so used cards (whose auth
// fails) are left untouched. The UID block and the sector keys are not written. Waits up to timeoutMs.
enum class WriteResult { NoTag, NotClassic, Empty, Done };
WriteResult cloneToCard(int& written, int& attempted, uint32_t timeoutMs);

// Write the current dump's data back onto a presented tag (restore/clone to the same or another tag).
// NTAG/Ultralight: the user data pages (4..). MIFARE Classic: the data blocks, authenticating each
// sector with the key dictionary (so it works on the original card, not only a default-key blank).
// Fills written/attempted. NotClassic means the tag type cannot be written here (an ISO 14443-4 card).
WriteResult writeDumpToTag(int& written, int& attempted, uint32_t timeoutMs);

// Format an NTAG/Ultralight: write an empty NDEF and zero the user data pages (bounded by the tag's
// capability container, so the lock/config pages are never touched). Destructive. Fills pages with how
// many were written. NotClassic means it is not an NTAG/Ultralight (only those are formatted here).
WriteResult formatTag(int& pages, uint32_t timeoutMs);

// NTAG password protection (NTAG213/215/216). setNtagPassword protects the data pages with `pwd` (4
// bytes); removeNtagPassword clears the protection, authenticating with `pwd` first (so it must be the
// current password). NotClassic = not a recognised NTAG; Empty = the write was refused (e.g. a wrong
// password, or the tag is already protected with another one). The PACK is set to 00 00.
WriteResult setNtagPassword(const uint8_t pwd[4], uint32_t timeoutMs);
WriteResult removeNtagPassword(const uint8_t pwd[4], uint32_t timeoutMs);

// The bytes of the last dump, for the on-screen hex/ASCII view. dumpData() is valid for dumpLen()
// bytes; dumpLen() is 0 until the first dump of the session. dumpIsClassic() marks a 16-byte-block
// (MIFARE Classic) layout, so the view can label sectors and the key trailer.
const uint8_t* dumpData();
int dumpLen();
bool dumpIsClassic();

// Edit one byte of the in-RAM dump (the on-screen hex editor), then write it back with writeDumpToTag.
// Out-of-range indices are ignored.
void dumpSetByte(int index, uint8_t value);

// Load a saved .bin from the SD card back into the dump buffer, so it can be viewed or written to a
// card again after a reboot (when the in-RAM dump is gone). A 1 KB file is taken as a MIFARE Classic
// 1K layout (what dumpToSd writes for a Classic), anything else as an Ultralight/NTAG page dump.
// Fills bytes with the length read. False if no SD card or the file cannot be read.
bool loadDump(const char* path, int& bytes);

// NDEF (the URL / text format on NTAG stickers). lastNdef() is the decoded content of the last
// Ultralight/NTAG dump ("" if none). readNdef reads a tag now and decodes it. writeNdefUri/Text build
// an NDEF message and write it to a presented NTAG (NotClassic here means "present an NTAG").
const char* lastNdef();
bool readNdef(char* out, size_t size, uint32_t timeoutMs);
WriteResult writeNdefUri(const char* uri, uint32_t timeoutMs);
WriteResult writeNdefText(const char* text, uint32_t timeoutMs);

// MIFARE Classic key dictionary. Beyond the built-in well-known keys, more can be added to crack a
// card whose keys are not built in (the reliable alternative to a nested attack): addKey parses a
// 6-byte key as 12 hex digits (separators ignored); loadKeys reads /mantis/nfc/keys.txt (one hex key
// per line) and returns how many new ones it added; keyCount is the dictionary size now. A dump
// automatically loads keys.txt first.
bool addKey(const char* hex);
int loadKeys();
int keyCount();

// Recognition: is there already a saved dump of this UID in /mantis/nfc? (The dumps are named by UID.)
// Fills name with the matching file, if any. False if no SD card or no match.
bool recognize(const uint8_t* uid, uint8_t uidLen, char* name, size_t nameSize);

// Emulate the last read tag's UID to an external reader (best-effort, UID only - no MIFARE data or
// keys). Blocks up to timeoutMs; true if a reader activated us. Reading works again afterwards. For
// the console; the screen uses the continuous form below.
bool emulate(uint32_t timeoutMs);

// Continuous UID emulation: present the last read tag's UID until emulateStop(), so a phone/reader has
// time to come close (the blocking form's short window was not enough). emulateStart arms it (false if
// no tag has been read); poll() picks up each time a reader activates us (emulateReads() counts them)
// and re-arms; emulateStop() returns to reader mode and resumes scanning. emulating() is the state.
bool emulateStart();
void emulateStop();
bool emulating();
bool emulateFull();  // true = serving an NTAG/Ultralight dump's content; false = UID only
int emulateReads();

}  // namespace mantis::nfc
