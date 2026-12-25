// Mantis - SD card on an SPI bus (shared with the W5500 Ethernet on boards that have both).
//
// The card is mounted at "/sd" (FAT32 or exFAT). Mantis has no card-detect pin: the card is
// mounted at start and again on request (console "sd mount", SD card screen).
//
// On boards where the card shares its SPI bus with another SPI device (the W5500 Ethernet uses
// the same host on the ESP32-S3 Nano), only one driver can own the bus at a time: call
// releaseBus() to hand it over.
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
// Whether the mounted card still answers, for the Diagnostics screen: its first sector is read. False
// with no card mounted, or once the card was pulled out (the mount itself does not notice).
bool responds();

// Gives up the SPI bus so another driver on the same host (the W5500 Ethernet) can own it:
// unmounts the card and tears the SD SPI driver down. Mount() again afterwards to get it back.
void releaseBus();

struct Info {
    const char* type;     // "SDHC", "SD", "MMC"
    uint64_t cardBytes;   // size of the card
    uint64_t totalBytes;  // size of the file system
    uint64_t usedBytes;
};

// False if no card is mounted.
bool info(Info& out);

// Formats the card: a new, empty FAT file system (FatFs f_mkfs), then mounts it again. A real format,
// so it also frees the space that deleting files cannot - clusters left taken by writes cut short (a
// restart in the middle of a recording). If the format fails, every file and folder is deleted instead.
// False if no card is mounted or neither worked.
bool eraseAll();

// Looks for swapped wires: tries the four SD pins of the profile in every order and returns how
// many orders reach the card; for each one, `found` is called with SCK, MOSI, MISO, CS.
// Unmounts the card first; mount() again afterwards.
int probeWiring(void (*found)(int sck, int mosi, int miso, int cs, void* ctx), void* ctx);

}  // namespace mantis::sdcard
