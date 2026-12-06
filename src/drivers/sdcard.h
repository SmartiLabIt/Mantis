// Mantis - SD card on its own SPI bus.
//
// The card is mounted at "/sd" (FAT32 or exFAT). Mantis has no card-detect pin: the card is
// mounted at start and again on request (console "sd mount", SD card screen).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::sdcard {

// Mounts the card. True if it is mounted (now or already).
bool mount();
void unmount();
bool mounted();

struct Info {
    const char* type;     // "SDHC", "SD", "MMC"
    uint64_t cardBytes;   // size of the card
    uint64_t totalBytes;  // size of the file system
    uint64_t usedBytes;
};

// False if no card is mounted.
bool info(Info& out);

// Deletes every file and folder on the card (the SD library has no true format). False if no card
// is mounted; entries it cannot delete (such as "System Volume Information") are skipped.
bool eraseAll();

// Looks for swapped wires: tries the four SD pins of the profile in every order and returns how
// many orders reach the card; for each one, `found` is called with SCK, MOSI, MISO, CS.
// Unmounts the card first; mount() again afterwards.
int probeWiring(void (*found)(int sck, int mosi, int miso, int cs, void* ctx), void* ctx);

}  // namespace mantis::sdcard
