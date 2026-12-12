// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "sdcard.h"

#include <Arduino.h>
#include <SD.h>
#include <SPI.h>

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

// Deletes a path and, for a folder, its contents. Collects each folder's children before deleting,
// so iteration is never disturbed by the deletions. Depth on a Mantis card is 1-2 levels.
void removeRecursive(const char* path, int depth) {
    File e = SD.open(path);
    if (!e) return;
    if (!e.isDirectory()) {
        e.close();
        SD.remove(path);
        return;
    }
    char children[20][96];
    bool dirs[20];
    int n = 0;
    for (File c = e.openNextFile(); c && n < 20; c = e.openNextFile()) {
        strlcpy(children[n], c.path(), sizeof(children[n]));
        dirs[n] = c.isDirectory();
        ++n;
        c.close();
    }
    e.close();
    for (int i = 0; i < n; ++i) {
        if (dirs[i] && depth < 6) removeRecursive(children[i], depth + 1);
        else if (!dirs[i]) SD.remove(children[i]);
    }
    SD.rmdir(path);
}

}  // namespace

bool eraseAll() {
    if (!g_mounted) return false;
    File root = SD.open("/");
    if (!root) return false;
    char top[24][96];
    bool dirs[24];
    int n = 0;
    for (File c = root.openNextFile(); c && n < 24; c = root.openNextFile()) {
        strlcpy(top[n], c.path(), sizeof(top[n]));
        dirs[n] = c.isDirectory();
        ++n;
        c.close();
    }
    root.close();
    for (int i = 0; i < n; ++i) {
        if (dirs[i]) removeRecursive(top[i], 1);
        else SD.remove(top[i]);
    }
    MLOGI("sd", "erased the card (%d top-level entries)", n);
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
