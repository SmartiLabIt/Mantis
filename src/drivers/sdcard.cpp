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

}  // namespace

bool mount() {
    if (g_mounted) return true;
    const hal::SdDef& sd = hal::board().sd;
    if (sd.cs == hal::kNoPin) return false;
    if (g_spi == nullptr) {
        g_spi = new SPIClass(arduinoBus(sd.bus.host));
        g_spi->begin(sd.bus.sck, sd.bus.miso, sd.bus.mosi, sd.cs);
    }
    g_mounted = SD.begin(sd.cs, *g_spi, sd.spiHz, "/sd", 5, false);
    if (g_mounted) {
        Info i;
        info(i);
        MLOGI("sd", "%s card, %.1f GB, %.1f GB used", i.type, i.cardBytes / 1e9, i.usedBytes / 1e9);
    } else {
        SD.end();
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
