// Mantis - low-level nRF24L01+ SPI access. See nrf24_radio.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "nrf24_radio.h"

#include <Arduino.h>
#include <SPI.h>

#include <cstring>

#include "hal/hal.h"

namespace mantis::nrf24radio {

namespace {

SPIClass* g_spi = nullptr;
int8_t g_ce = hal::kNoPin;
int8_t g_csn = hal::kNoPin;
bool g_available = false;
StopFn g_owner = nullptr;

uint8_t arduinoBus(hal::SpiHost host) {
#if defined(HSPI)
    return host == hal::SpiHost::Secondary ? HSPI : FSPI;
#else
    (void)host;
    return FSPI;  // chips with one general-purpose SPI controller (ESP32-C5)
#endif
}

// Send `cmd`, then exchange `len` bytes (out -> in through the same buffer). Returns the STATUS byte.
uint8_t xfer(uint8_t cmd, uint8_t* data, size_t len) {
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
    g_ce = d.ce;
    g_csn = d.csn;
    pinMode(g_csn, OUTPUT);
    digitalWrite(g_csn, HIGH);
    pinMode(g_ce, OUTPUT);
    digitalWrite(g_ce, LOW);
    if (g_spi == nullptr) {
        g_spi = new SPIClass(arduinoBus(d.bus.host));
        g_spi->begin(d.bus.sck, d.bus.miso, d.bus.mosi, d.csn);
    }
    g_available = true;
    return true;
}

bool available() { return g_available; }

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

void ce(bool on) {
    if (g_ce != hal::kNoPin) digitalWrite(g_ce, on ? HIGH : LOW);
}

bool present() {
    writeReg(kRfCh, 0x4C);
    const bool ok = readReg(kRfCh) == 0x4C;
    writeReg(kRfCh, 0x00);
    return ok;
}

void claim(StopFn stop) {
    if (g_owner != nullptr && g_owner != stop) {
        StopFn prev = g_owner;
        g_owner = nullptr;
        prev();  // stop the previous owner
    }
    g_owner = stop;
}

void release(StopFn stop) {
    if (g_owner == stop) {
        g_owner = nullptr;
        ce(false);
    }
}

}  // namespace mantis::nrf24radio
