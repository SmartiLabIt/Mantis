// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "sdcard.h"

#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <esp_heap_caps.h>
#include <ff.h>  // FatFs, under the SD library

#include <algorithm>

#include "core/log.h"
#include "hal/hal.h"

namespace mantis::sdcard {

namespace {

SPIClass* g_spi = nullptr;
bool g_mounted = false;

uint8_t arduinoBus(hal::SpiHost host) {
#if defined(HSPI)
    return host == hal::SpiHost::Secondary ? HSPI : FSPI;
#else
    (void)host;
    return FSPI;  // chips with one general-purpose SPI controller (ESP32-C5)
#endif
}

// Pulse the card back into SPI idle. An MCU reset with no card power-cycle (the whole debug session:
// re-flashing, USB dropping) can leave the card hung mid-transaction, so it never answers CMD0 and the
// mount fails with "Card Failed cmd 0x00" - which no amount of re-initialising the ESP's SPI host
// clears, because the card itself is stuck. The SD spec's own wake-up applies here: with CS and DI
// (MOSI) held high, send >= 74 clock pulses at ~100-400 kHz; the card drops to SPI idle and accepts
// CMD0. This recovers a stuck card from software (an 'sd mount'), so a sealed device needs no opening.
void kickCardIntoSpi(const hal::SdDef& sd) {
    pinMode(sd.cs, OUTPUT);
    digitalWrite(sd.cs, HIGH);     // CS high the whole time: no command, just clocks
    pinMode(sd.bus.mosi, OUTPUT);
    digitalWrite(sd.bus.mosi, HIGH);  // DI high (idle level) during the wake-up clocks
    pinMode(sd.bus.sck, OUTPUT);
    digitalWrite(sd.bus.sck, LOW);
    for (int i = 0; i < 200; ++i) {   // >= 74; 200 for a solid margin, ~125 kHz
        digitalWrite(sd.bus.sck, HIGH);
        delayMicroseconds(3);
        digitalWrite(sd.bus.sck, LOW);
        delayMicroseconds(3);
    }
}

}  // namespace

bool mount() {
    if (g_mounted) return true;
    const hal::SdDef& sd = hal::board().sd;
    if (sd.cs == hal::kNoPin) return false;
    // Three tries. A failed SD.begin (right after a reset, or when the shared SPI bus was left dirty by
    // the Ethernet/W5500 path) leaves the sdspi device and the SPI host half-initialised, so each retry
    // rebuilds both from scratch. Before each try the card is pulsed back into SPI idle, so a card left
    // stuck by a reset (no power-cycle) recovers without opening the case.
    for (int attempt = 0; attempt < 3 && !g_mounted; ++attempt) {
        if (g_spi != nullptr) {  // tear any half-initialised bus down before the wake-up pulses
            g_spi->end();
            delete g_spi;
            g_spi = nullptr;
        }
        kickCardIntoSpi(sd);
        g_spi = new SPIClass(arduinoBus(sd.bus.host));
        g_spi->begin(sd.bus.sck, sd.bus.miso, sd.bus.mosi, sd.cs);
        g_mounted = SD.begin(sd.cs, *g_spi, sd.spiHz, "/sd", 5, false);
        if (!g_mounted) {
            SD.end();
            if (g_spi != nullptr) {
                g_spi->end();
                delete g_spi;
                g_spi = nullptr;  // the next attempt re-creates the SPI bus clean
            }
        }
    }
    if (g_mounted) {
        Info i;
        info(i);
        MLOGI("sd", "%s card, %.1f GB, %.1f GB used", i.type, i.cardBytes / 1e9, i.usedBytes / 1e9);
    } else {
        MLOGI("sd", "no card, or not readable (FAT32/exFAT)");
    }
    return g_mounted;
}

void unmount() {
    if (!g_mounted) return;
    SD.end();
    g_mounted = false;
    MLOGI("sd", "unmounted: the card can be removed");
}

bool mounted() { return g_mounted; }

bool responds() {
    if (!g_mounted) return false;
    static uint8_t* sector = nullptr;  // on the heap at first use: static RAM is short on the S3
    if (sector == nullptr) sector = static_cast<uint8_t*>(malloc(512));
    return sector != nullptr && SD.readRAW(sector, 0);
}

void releaseBus() {
    // SD.end() unmounts and removes the sdspi device, but does not free the SPI host, so another
    // driver on the same bus still sees it as "already initialized". Tear the SD SPI driver down
    // here; the Ethernet tool frees the IDF host before it brings the W5500 up.
    SD.end();  // safe to call even with no card: clears the boot mount attempt too
    g_mounted = false;
    if (g_spi != nullptr) {
        g_spi->end();
        delete g_spi;
        g_spi = nullptr;
    }
    MLOGI("sd", "released the SPI bus");
}

namespace {

// Deletes a path and, for a folder, its contents: a page of entries at a time, again and again until the
// folder is empty (a folder of a long-used card holds hundreds of files), then the folder itself.
void removeRecursive(const char* path, int depth) {
    File e = SD.open(path);
    if (!e) return;
    if (!e.isDirectory()) {
        e.close();
        SD.remove(path);
        return;
    }
    e.close();
    char children[16][96];
    bool dirs[16];
    for (int round = 0; round < 1000; ++round) {
        File d = SD.open(path);
        if (!d) break;
        int n = 0;
        for (File c = d.openNextFile(); c && n < 16; c = d.openNextFile()) {
            strlcpy(children[n], c.path(), sizeof(children[n]));
            dirs[n] = c.isDirectory();
            ++n;
            c.close();
        }
        d.close();
        if (n == 0) break;
        int removed = 0;
        for (int i = 0; i < n; ++i) {
            if (dirs[i] && depth < 6) {
                removeRecursive(children[i], depth + 1);
                if (!SD.exists(children[i])) ++removed;
            } else if (!dirs[i] && SD.remove(children[i])) {
                ++removed;
            }
        }
        if (removed == 0) break;  // what is left cannot be deleted ("System Volume Information")
    }
    if (strcmp(path, "/") != 0) SD.rmdir(path);
}

// The FatFs drive of the card: the SD library takes the first free one, and the card is the only FAT
// volume on the device; checked against the size the library reports. Empty if not found.
bool cardDrive(char drv[3]) {
    for (char d = '0'; d <= '3'; ++d) {
        drv[0] = d;
        drv[1] = ':';
        drv[2] = '\0';
        FATFS* fs = nullptr;
        DWORD freeClusters = 0;
        if (f_getfree(drv, &freeClusters, &fs) != FR_OK || fs == nullptr) continue;
#if FF_MAX_SS != FF_MIN_SS
        const uint64_t sector = fs->ssize;
#else
        const uint64_t sector = FF_MAX_SS;
#endif
        const uint64_t total = static_cast<uint64_t>(fs->n_fatent - 2) * fs->csize * sector;
        if (total == SD.totalBytes()) return true;
    }
    drv[0] = '\0';
    return false;
}

}  // namespace

bool eraseAll() {
    if (!g_mounted) return false;
    char drv[3];
    if (cardDrive(drv)) {
        const UINT len = 32 * 1024;  // the bigger, the fewer writes
        void* work = heap_caps_malloc(len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (work == nullptr) work = malloc(FF_MAX_SS);
        if (work != nullptr) {
            const MKFS_PARM opt = {FM_FAT | FM_FAT32, 2, 0, 0, 0};  // FAT16/32 as the size calls for, two FATs
            const FRESULT r = f_mkfs(drv, &opt, work, heap_caps_get_allocated_size(work) >= len ? len : FF_MAX_SS);
            free(work);
            // The SD library's view of the old file system is gone: mount the new one.
            SD.end();
            g_mounted = false;
            const bool remounted = mount();
            if (r == FR_OK && remounted) {
                MLOGI("sd", "formatted the card (new FAT file system on %s)", drv);
                return true;
            }
            MLOGW("sd", "format failed (FatFs %d): deleting the files instead", static_cast<int>(r));
            if (!remounted) return false;
        }
    }
    removeRecursive("/", 0);
    MLOGI("sd", "erased every file on the card");
    return true;
}

int probeWiring(void (*found)(int sck, int mosi, int miso, int cs, void* ctx), void* ctx) {
    const hal::SdDef& sd = hal::board().sd;
    if (sd.cs == hal::kNoPin) return 0;
    unmount();
    if (g_spi == nullptr) g_spi = new SPIClass(arduinoBus(sd.bus.host));
    const int pins[4] = {sd.bus.sck, sd.bus.mosi, sd.bus.miso, sd.cs};
    int order[4] = {0, 1, 2, 3};
    int hits = 0;
    do {
        const int sck = pins[order[0]], mosi = pins[order[1]], miso = pins[order[2]], cs = pins[order[3]];
        g_spi->end();
        g_spi->begin(sck, miso, mosi, cs);
        if (SD.begin(cs, *g_spi, 4000000, "/sd", 5, false)) {
            ++hits;
            if (found) found(sck, mosi, miso, cs, ctx);
        }
        SD.end();
    } while (std::next_permutation(order, order + 4));
    g_spi->end();
    g_spi->begin(sd.bus.sck, sd.bus.miso, sd.bus.mosi, sd.cs);
    return hits;
}

bool info(Info& out) {
    if (!g_mounted) return false;
    switch (SD.cardType()) {
        case CARD_MMC:  out.type = "MMC"; break;
        case CARD_SD:   out.type = "SD"; break;
        case CARD_SDHC: out.type = "SDHC"; break;
        default:        out.type = "unknown"; break;
    }
    out.cardBytes = SD.cardSize();
    out.totalBytes = SD.totalBytes();
    out.usedBytes = SD.usedBytes();
    return true;
}

}  // namespace mantis::sdcard
