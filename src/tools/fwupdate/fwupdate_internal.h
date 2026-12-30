// Mantis - tool "update": what its three files share. See fwupdate.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

#include <stddef.h>
#include <stdint.h>

#include "mantis_cli.h"

namespace mantis::fwupdate::detail {

// The product and the board codes as the SmartiLab console has them (Admin -> Firmware).
constexpr const char* kProduct = "mantis";
constexpr const char* kBoardS3 = "mantis-s3";
constexpr const char* kBoardC5 = "mantis-c5";
constexpr const char* kChipS3 = "ESP32-S3";
constexpr const char* kChipC5 = "ESP32-C5";
constexpr const char* kApiBase = "https://smartilab.it/sc/api/firmware";

// This board's code and chip as the console names them.
const char* ownBoard();
const char* ownChip();

// SHA-256 of this board's partition table: the 3072 bytes at 0x8000, as the console hashes the
// partitions.bin of a version. False if the flash cannot be read.
bool ownTableSha(uint8_t out[32]);

// The free app slot (nullptr on a single-app table) and its size.
const esp_partition_t* freeSlot();

// Writes a new app into the free slot, hashing it as it goes. Codes are mantis::otalink::Code.
struct Writer {
    esp_ota_handle_t handle = 0;
    const esp_partition_t* part = nullptr;
    mbedtls_sha256_context sha;
    uint8_t want[32];
    uint32_t size = 0;
    uint32_t written = 0;
    bool open = false;
    bool staged = false;  // written and checked, not set to boot yet (writerCommit does that)
    bool ready = false;   // written, checked and set to boot
};
uint8_t writerBegin(Writer& w, uint32_t size, const uint8_t sha[32]);
uint8_t writerWrite(Writer& w, const uint8_t* data, size_t len);
// Checks the size and the hash, has the bootloader check the image, and sets it to boot - or, with
// setBoot false, leaves it staged in the free slot for writerCommit.
uint8_t writerEnd(Writer& w, bool setBoot = true);
uint8_t writerCommit(Writer& w);
void writerAbort(Writer& w);

// The running app is a new one not kept yet: the bootloader goes back to the previous one at the next
// start unless it is kept (esp_ota_mark_app_valid_cancel_rollback) before.
bool runningPending();

// The C5: a new app installed by an S3 of 0.1.7 or later (Commit) is kept only when that S3 says so (Keep):
// the S3 keeps its own new app first, once it works with the C5. True while it waits for that.
bool radioAwaitsKeep();
#if defined(MANTIS_OTA_TEST)
// Test builds only (never released): the C5 behaves as after a Commit, for the tests of the rollback.
void radioTestAwaitKeep();
#endif

// This board's version, app slots and table hash, for the console.
void printOwnSlots(Output& out);

// The radio board's side (the C5): answers the S3 over the link.
void radioBegin();
void radioLoop();
// The S3's side: the checks, the installs, the settings. Only where there is a display (the Ed25519 check
// lives in the display board's libraries).
void mainBegin(CommandTable& commands);
void mainLoop();

}  // namespace mantis::fwupdate::detail
