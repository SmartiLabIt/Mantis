// Mantis - low-level nRF24L01+ SPI access. See nrf24_radio.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "nrf24_radio.h"

#include <Arduino.h>
#include <SPI.h>

#include <cstring>

#include "drivers/cc1101_radio.h"     // the C5 shares one SPI host between the W5500, the nRF24 and CC1101
#include "drivers/sx1262_radio.h"     // ...and the SX1262 LoRa; stop it too when taking the bus
#include "hal/hal.h"
#include "tools/ethernet/ethernet.h"

namespace mantis::nrf24radio {

namespace {

SPIClass* g_spi = nullptr;
int8_t g_ce = hal::kNoPin;
int8_t g_csn = hal::kNoPin;
bool g_pinsOk = false;   // the board profile has nRF24 pins
bool g_present = false;  // a register read-back matched at the boot probe
bool g_busUp = false;    // the nRF24 currently owns the shared SPI host
StopFn g_owner = nullptr;

uint8_t arduinoBus(hal::SpiHost host) {
#if defined(HSPI)
    return host == hal::SpiHost::Secondary ? HSPI : FSPI;
#else
    (void)host;
    return FSPI;  // chips with one general-purpose SPI controller (ESP32-C5)
#endif
}

// Take the shared SPI host for the nRF24. The C5 has a single SPI peripheral (FSPI) that the W5500
// also uses, and only one driver can own it, so the wired Ethernet is brought down first - the same
// rule the SD card and the W5500 follow on the S3. A no-op if we already hold the bus.
void busAcquire() {
    if (g_busUp) return;
    if (hal::has(hal::CapEthernet) && ethernet::started()) ethernet::down();
    cc1101radio::yieldBus();  // stop the CC1101 tool and free its SPIClass if it held the shared host
    sx1262radio::yieldBus();  // stop the LoRa monitor and free its SPIClass if it held the shared host
    const hal::Nrf24Def& d = hal::board().nrf24;
    // Hold the CC1101 deselected (CSN high) too, so it does not float the shared MISO. (No-op if none.)
    if (hal::board().cc1101.csn != hal::kNoPin) {
        pinMode(hal::board().cc1101.csn, OUTPUT);
        digitalWrite(hal::board().cc1101.csn, HIGH);
    }
    // The W5500 sits on the same MISO line. Until esp_eth owns it, its chip-select floats, so it can
    // drive MISO and corrupt an nRF24 read-back. Hold the W5500 deselected (CS high) while we use the
    // shared bus. (A no-op when there is no wired Ethernet on this board.)
    if (hal::has(hal::CapEthernet)) {
        const int8_t ecs = hal::board().ethernet.cs;
        if (ecs != hal::kNoPin) {
            pinMode(ecs, OUTPUT);
            digitalWrite(ecs, HIGH);
        }
    }
    // The SX1262 too. At boot this probe runs before the LoRa driver starts, so nothing drives its NSS
    // yet: left to itself the module answers on the shared MISO and the read-back fails ("no radio on
    // SPI" in the boot log, although the radio is fine). (A no-op when there is no LoRa on this board.)
    if (hal::board().lora.nss != hal::kNoPin) {
        pinMode(hal::board().lora.nss, OUTPUT);
        digitalWrite(hal::board().lora.nss, HIGH);
    }
    if (g_spi == nullptr) g_spi = new SPIClass(arduinoBus(d.bus.host));
    g_spi->begin(d.bus.sck, d.bus.miso, d.bus.mosi, d.csn);
    hal::busPads(d.bus, d.csn);  // the board's drive strength on the shared bus (BusPadsDef)
    g_busUp = true;
}

// Hand the shared SPI host back (frees it so the W5500 can take it again). A no-op if we do not hold it.
void busRelease() {
    if (!g_busUp) return;
    if (g_spi) g_spi->end();
    g_busUp = false;
}

// Send `cmd`, then exchange `len` bytes (out -> in through the same buffer). Returns the STATUS byte.
uint8_t xfer(uint8_t cmd, uint8_t* data, size_t len) {
    if (!g_busUp || g_spi == nullptr) return 0xFF;  // the bus is not ours right now
    g_spi->beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
    digitalWrite(g_csn, LOW);
    const uint8_t status = g_spi->transfer(cmd);
    for (size_t i = 0; i < len; ++i) data[i] = g_spi->transfer(data[i]);
    digitalWrite(g_csn, HIGH);
    g_spi->endTransaction();
    return status;
}

}  // namespace

bool begin() {
    const hal::Nrf24Def& d = hal::board().nrf24;
    if (d.csn == hal::kNoPin || d.ce == hal::kNoPin) return false;
    if (g_pinsOk) return true;  // the other nRF24 tool set it up already
    g_ce = d.ce;
    g_csn = d.csn;
    pinMode(g_csn, OUTPUT);
    digitalWrite(g_csn, HIGH);
    pinMode(g_ce, OUTPUT);
    digitalWrite(g_ce, LOW);
    g_pinsOk = true;
    // Probe once: take the bus, read a register back, then hand it back so the W5500 can use it.
    busAcquire();
    g_present = present();
    busRelease();
    return true;
}

bool available() { return g_pinsOk; }

uint8_t readReg(uint8_t reg) {
    uint8_t v = 0xFF;  // dummy clocked out while the register value is clocked in
    xfer(static_cast<uint8_t>(0x00 | reg), &v, 1);
    return v;
}

void writeReg(uint8_t reg, uint8_t value) { xfer(static_cast<uint8_t>(0x20 | reg), &value, 1); }

void writeRegBuf(uint8_t reg, const uint8_t* data, size_t len) {
    uint8_t tmp[32];
    if (len > sizeof(tmp)) len = sizeof(tmp);
    memcpy(tmp, data, len);
    xfer(static_cast<uint8_t>(0x20 | reg), tmp, len);
}

uint8_t command(uint8_t cmd) { return xfer(cmd, nullptr, 0); }

void readRxPayload(uint8_t* buf, size_t len) {
    for (size_t i = 0; i < len; ++i) buf[i] = 0xFF;
    xfer(kCmdReadRxPayload, buf, len);
}

void writeCmdBuf(uint8_t cmd, const uint8_t* data, size_t len) {
    uint8_t tmp[32];
    if (len > sizeof(tmp)) len = sizeof(tmp);
    memcpy(tmp, data, len);
    xfer(cmd, tmp, len);  // e.g. W_TX_PAYLOAD (0xA0) followed by the payload bytes
}

void ce(bool on) {
    if (g_ce != hal::kNoPin) digitalWrite(g_ce, on ? HIGH : LOW);
}

bool present() {
    // Without the bus a read-back cannot work (xfer() returns at once), so answer with the last probe.
    // The tools ask right after begin(), which has already handed the bus back: probing again there
    // logged "no radio on SPI" at every boot, with the radio in place and answering.
    if (!g_busUp) return g_present;
    writeReg(kRfCh, 0x4C);
    g_present = readReg(kRfCh) == 0x4C;
    writeReg(kRfCh, 0x00);
    return g_present;
}

bool detected() { return g_present; }
bool holding() { return g_busUp; }

bool probe() {
    if (!g_pinsOk) return false;
    if (g_busUp) return g_present;  // a tool has the radio: its own start read it back
    busAcquire();
    present();
    busRelease();
    return g_present;
}

void claim(StopFn stop) {
    if (g_owner != nullptr && g_owner != stop) {
        StopFn prev = g_owner;
        g_owner = nullptr;
        prev();  // stop the previous owner
    }
    busAcquire();  // make sure the shared SPI host is ours (brings Ethernet down if it held it)
    g_owner = stop;
}

void release(StopFn stop) {
    if (g_owner == stop) {
        g_owner = nullptr;
        ce(false);
        busRelease();  // hand the shared SPI host back to the W5500
    }
}

void yieldBus() {
    if (g_owner != nullptr) {  // stop the active tool so its state stays consistent
        StopFn prev = g_owner;
        g_owner = nullptr;
        prev();
    }
    busRelease();
}

}  // namespace mantis::nrf24radio
