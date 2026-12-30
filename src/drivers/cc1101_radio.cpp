// Mantis - low-level CC1101 sub-GHz SPI access. See cc1101_radio.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "cc1101_radio.h"

#include <Arduino.h>
#include <SPI.h>

#include "drivers/nrf24_radio.h"      // the C5 shares one SPI host between the W5500, the nRF24 and this
#include "drivers/sx1262_radio.h"     // ...and the SX1262 LoRa; stop it too when taking the bus
#include "hal/hal.h"
#include "tools/ethernet/ethernet.h"

namespace mantis::cc1101radio {

namespace {

constexpr uint32_t kSpiHz = 1000000;  // 1 MHz: safe on the C5's dupont wires (as the W5500/nRF24 bus)

SPIClass* g_spi = nullptr;
hal::SpiBus g_bus{};
int8_t g_csn = hal::kNoPin;
int8_t g_miso = hal::kNoPin;
int8_t g_gdo0 = hal::kNoPin;
bool g_pinsOk = false;
bool g_present = false;
uint8_t g_version = 0;
bool g_busUp = false;
StopFn g_owner = nullptr;

uint8_t arduinoBus(hal::SpiHost host) {
#if defined(HSPI)
    return host == hal::SpiHost::Secondary ? HSPI : FSPI;
#else
    (void)host;
    return FSPI;  // the ESP32-C5 has one general-purpose SPI controller
#endif
}

// SO (MISO) goes low once the chip is ready after CSN falls; poll it up to ~2 ms. A no-op if MISO is
// not known (returns true so a bring-up still proceeds).
bool waitReady() {
    if (g_miso == hal::kNoPin) return true;
    for (int i = 0; i < 2000; ++i) {
        if (digitalRead(g_miso) == LOW) return true;
        delayMicroseconds(1);
    }
    return false;
}

// Take the shared SPI host for the CC1101. The C5 has a single SPI peripheral (FSPI) that the W5500 and
// the nRF24 also use, and only one driver can own it: bring the wired Ethernet down and stop the nRF24
// first, and hold their chip-selects high so neither floats the shared MISO. A no-op if we hold it.
void busAcquire() {
    if (g_busUp) return;
    if (hal::has(hal::CapEthernet) && ethernet::started()) ethernet::down();
    nrf24radio::yieldBus();   // stop the nRF24 tool and free its SPIClass on the shared host
    sx1262radio::yieldBus();  // stop the LoRa monitor and free its SPIClass on the shared host
    const hal::BoardDef& b = hal::board();
    if (hal::has(hal::CapEthernet) && b.ethernet.cs != hal::kNoPin) {
        pinMode(b.ethernet.cs, OUTPUT);
        digitalWrite(b.ethernet.cs, HIGH);
    }
    if (b.nrf24.csn != hal::kNoPin) {
        pinMode(b.nrf24.csn, OUTPUT);
        digitalWrite(b.nrf24.csn, HIGH);
    }
    // The SX1262 too: at boot this driver starts before the LoRa one, so nothing drives the LoRa NSS
    // yet and the module can answer on the shared MISO, failing the CC1101 boot probe.
    if (b.lora.nss != hal::kNoPin) {
        pinMode(b.lora.nss, OUTPUT);
        digitalWrite(b.lora.nss, HIGH);
    }
    if (g_spi == nullptr) g_spi = new SPIClass(arduinoBus(g_bus.host));
    g_spi->begin(g_bus.sck, g_bus.miso, g_bus.mosi, g_csn);
    hal::busPads(g_bus, g_csn);  // the board's drive strength on the shared bus (BusPadsDef)
    digitalWrite(g_csn, HIGH);
    g_busUp = true;
}

// Hand the shared SPI host back (frees it so the W5500 or the nRF24 can take it). A no-op if not held.
void busRelease() {
    if (!g_busUp) return;
    if (g_spi) g_spi->end();
    g_busUp = false;
}

}  // namespace

bool begin() {
    const hal::Cc1101Def& d = hal::board().cc1101;
    if (d.csn == hal::kNoPin) return false;
    if (g_pinsOk) return true;
    g_bus = d.bus;
    g_csn = d.csn;
    g_miso = d.bus.miso;
    g_gdo0 = d.gdo0;
    pinMode(g_csn, OUTPUT);
    digitalWrite(g_csn, HIGH);
    if (g_gdo0 != hal::kNoPin) pinMode(g_gdo0, INPUT);
    g_pinsOk = true;
    // Probe once: take the bus, reset, read VERSION, then hand the bus back.
    busAcquire();
    reset();
    g_present = present();
    busRelease();
    return true;
}

bool available() { return g_pinsOk; }
uint8_t version() { return g_version; }

void reset() {
    if (!g_busUp || g_spi == nullptr) return;
    // Datasheet power-on/manual reset: toggle CSN, then SRES, waiting for SO (MISO) to go low (ready).
    digitalWrite(g_csn, HIGH);
    delayMicroseconds(5);
    digitalWrite(g_csn, LOW);
    delayMicroseconds(10);
    digitalWrite(g_csn, HIGH);
    delayMicroseconds(45);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_csn, LOW);
    waitReady();
    g_spi->transfer(kSRES);
    waitReady();
    digitalWrite(g_csn, HIGH);
    g_spi->endTransaction();
    delay(1);
}

uint8_t readReg(uint8_t addr) {
    if (!g_busUp || g_spi == nullptr) return 0xFF;
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_csn, LOW);
    g_spi->transfer(static_cast<uint8_t>(addr | 0x80));  // read, single
    const uint8_t v = g_spi->transfer(0x00);
    digitalWrite(g_csn, HIGH);
    g_spi->endTransaction();
    return v;
}

uint8_t readStatus(uint8_t addr) {
    if (!g_busUp || g_spi == nullptr) return 0xFF;
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_csn, LOW);
    g_spi->transfer(static_cast<uint8_t>(addr | 0xC0));  // read + burst (status registers)
    const uint8_t v = g_spi->transfer(0x00);
    digitalWrite(g_csn, HIGH);
    g_spi->endTransaction();
    return v;
}

void writeReg(uint8_t addr, uint8_t value) {
    if (!g_busUp || g_spi == nullptr) return;
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_csn, LOW);
    g_spi->transfer(addr);
    g_spi->transfer(value);
    digitalWrite(g_csn, HIGH);
    g_spi->endTransaction();
}

void writeBurst(uint8_t addr, const uint8_t* data, size_t len) {
    if (!g_busUp || g_spi == nullptr) return;
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_csn, LOW);
    g_spi->transfer(static_cast<uint8_t>(addr | 0x40));  // burst write
    for (size_t i = 0; i < len; ++i) g_spi->transfer(data[i]);
    digitalWrite(g_csn, HIGH);
    g_spi->endTransaction();
}

uint8_t strobe(uint8_t cmd) {
    if (!g_busUp || g_spi == nullptr) return 0xFF;
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_csn, LOW);
    const uint8_t status = g_spi->transfer(cmd);
    digitalWrite(g_csn, HIGH);
    g_spi->endTransaction();
    return status;
}

bool present() {
    g_version = readStatus(kVERSION);
    return g_version != 0x00 && g_version != 0xFF;  // a real CC1101 returns e.g. 0x04 / 0x14 / 0x17
}

bool detected() { return g_present; }
bool holding() { return g_busUp; }

bool probe() {
    if (!g_pinsOk) return false;
    if (g_busUp) return g_present;  // a tool has the radio: it answered when the tool took it
    busAcquire();
    g_present = present();
    busRelease();
    return g_present;
}

int rssiDbm() {
    const uint8_t raw = readStatus(kRSSI);
    const int r = raw >= 128 ? (static_cast<int>(raw) - 256) : static_cast<int>(raw);
    return r / 2 - 74;  // CC1101 RSSI offset is ~74 dB at 433 MHz
}

int gdo0Pin() { return g_gdo0; }

void claim(StopFn stop) {
    if (g_owner != nullptr && g_owner != stop) {
        StopFn prev = g_owner;
        g_owner = nullptr;
        prev();  // stop the previous owner
    }
    busAcquire();  // take the shared SPI host (brings Ethernet down / stops the nRF24 if they held it)
    g_owner = stop;
}

void release(StopFn stop) {
    if (g_owner == stop) {
        g_owner = nullptr;
        if (g_busUp && g_spi) strobe(kSIDLE);  // leave the radio idle
        busRelease();
    }
}

void yieldBus() {
    if (g_owner != nullptr) {
        StopFn prev = g_owner;
        g_owner = nullptr;
        prev();
    }
    busRelease();
}

}  // namespace mantis::cc1101radio
