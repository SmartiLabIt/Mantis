// Mantis - the ticket of an update over the air, as the SmartiLab console signs it.
//
// The device asks smartilab.it for the released version of its board and gets a ticket
//   SLFW1.<data>.<signature>
// with data and signature in base64url without padding; the signature is Ed25519 over the bytes of the
// data, which are JSON: product, board, chip, version, notes and, for each file of the version, what it
// is, where it goes, its size, its SHA-256 and the address to download it from. This is the pure part:
// splitting and decoding the ticket, reading the JSON, comparing versions. The signature itself is
// checked by the firmware (the Ed25519 library is on the board), host-tested in test/test_fwticket.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::fwticket {

constexpr const char* kPrefix = "SLFW1";
constexpr size_t kMaxParts = 6;
constexpr size_t kSignatureLen = 64;

// One file of the version.
struct Part {
    char kind[12];       // "bootloader", "partitions", "otadata", "app", "merged" or "data"
    uint32_t offset;     // where it goes in the flash
    uint32_t size;       // bytes
    uint8_t sha256[32];
    char url[200];       // where to download it (an absolute address)
};

struct Ticket {
    int v;                  // 1
    char type[16];          // "fw-update"
    char product[32];       // "mantis"
    char board[32];         // "mantis-s3"
    char chip[16];          // "ESP32-S3"
    char version[24];       // "0.2.0"
    uint32_t release;       // the console's number of the version
    uint32_t at;            // when the ticket was made (Unix time, UTC)
    char notes[480];        // the news, one per line ('\n' between them); longer: cut, with "..."
    bool hasPartitions;     // false when the version is one merged image
    uint8_t partitions[32]; // SHA-256 of the partition table (the 3072 bytes at 0x8000)
    Part parts[kMaxParts];
    uint8_t partCount;
};

// Decodes base64url (no padding; '=' is accepted at the end). Returns the number of bytes written to
// `out`, or -1 if the text is not base64url or does not fit.
int base64urlDecode(const char* text, size_t len, uint8_t* out, size_t cap);

// Splits a ticket: checks the prefix, decodes the data into `data` (its length in *dataLen) and the
// 64-byte signature into `signature`. False if the prefix is not SLFW1, there are not three pieces or
// a piece does not decode.
bool split(const char* ticket, uint8_t* data, size_t cap, size_t* dataLen, uint8_t signature[kSignatureLen]);

// Reads the JSON data of a ticket. False if it is not a JSON object or a field the device needs is
// missing or of the wrong kind (v, type, product, board, chip, version, parts). Unknown fields are
// skipped.
bool parse(const char* json, size_t len, Ticket& out);

// Compares two versions number by number ("0.10.1" > "0.9.7"). Reading stops at the first character
// that is neither a digit nor a dot, so "0.1.0+f2305b2" counts as 0.1.0. Returns -1, 0 or 1.
int compareVersions(const char* a, const char* b);

// The first part of the given kind, or nullptr.
const Part* findPart(const Ticket& t, const char* kind);

// 64 hex digits to 32 bytes. False if the text is not exactly that.
bool hexToSha(const char* hex, size_t len, uint8_t out[32]);

}  // namespace mantis::fwticket
