// Mantis - tool "nrf24": 2.4 GHz activity view. See nrf24.h.
//
// A small self-contained nRF24L01+ driver (no external library): enough to tune a channel, enter RX
// and read the Received Power Detector. The RPD is set when a carrier above about -64 dBm was present
// during RX, so sweeping every channel maps where the 2.4 GHz band is busy (Wi-Fi, BLE, drones,
// wireless dongles). The sweep runs a few channels per loop turn so it never blocks the UI.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "nrf24.h"

#include <Arduino.h>
#include <SPI.h>

#include <cstdio>

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"

namespace mantis {

namespace nrf24 {

namespace {

// nRF24L01+ registers and commands.
constexpr uint8_t kRegConfig = 0x00;
constexpr uint8_t kRegEnAa = 0x01;
constexpr uint8_t kRegRfCh = 0x05;
constexpr uint8_t kRegRfSetup = 0x06;
constexpr uint8_t kRegStatus = 0x07;
constexpr uint8_t kRegRpd = 0x09;
constexpr uint8_t kCmdRead = 0x00;   // | register
constexpr uint8_t kCmdWrite = 0x20;  // | register
constexpr uint8_t kCmdFlushRx = 0xE2;

constexpr int kDwellUs = 140;        // RX time per channel before reading the RPD (needs > ~130 us)
constexpr int kChansPerSweepStep = 6;  // channels measured per poll(): keeps each turn under ~1 ms

SPIClass* g_spi = nullptr;
int8_t g_ce = hal::kNoPin;
int8_t g_csn = hal::kNoPin;
bool g_begun = false;
bool g_present = false;
int g_cursor = 0;
uint32_t g_sweeps = 0;
Spectrum g_spectrum;

uint8_t arduinoBus(hal::SpiHost host) {
#if defined(HSPI)
    return host == hal::SpiHost::Secondary ? HSPI : FSPI;
#else
    (void)host;
    return FSPI;  // chips with one general-purpose SPI controller (ESP32-C5)
#endif
}

void ce(bool on) { digitalWrite(g_ce, on ? HIGH : LOW); }

// Send `cmd`, then exchange `len` bytes (out -> in through the same buffer). Returns the STATUS byte.
uint8_t transfer(uint8_t cmd, uint8_t* data, size_t len) {
    g_spi->beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
    digitalWrite(g_csn, LOW);
    const uint8_t status = g_spi->transfer(cmd);
    for (size_t i = 0; i < len; ++i) data[i] = g_spi->transfer(data[i]);
    digitalWrite(g_csn, HIGH);
    g_spi->endTransaction();
    return status;
}

uint8_t readReg(uint8_t reg) {
    uint8_t v = 0xFF;  // dummy clocked out while the register value is clocked in
    transfer(kCmdRead | reg, &v, 1);
    return v;
}

void writeReg(uint8_t reg, uint8_t value) { transfer(kCmdWrite | reg, &value, 1); }

void flushRx() { transfer(kCmdFlushRx, nullptr, 0); }

void radioInit() {
    ce(false);
    writeReg(kRegConfig, 0x00);   // power down
    delay(5);
    writeReg(kRegEnAa, 0x00);     // no auto-ack
    writeReg(kRegRfSetup, 0x06);  // 1 Mbps, 0 dBm
    writeReg(kRegStatus, 0x70);   // clear any latched flags
    writeReg(kRegConfig, 0x03);   // PWR_UP | PRIM_RX (CRC off: we only want carrier detect)
    delay(2);                     // power-up to standby
}

bool measure(uint8_t channel) {
    ce(false);
    writeReg(kRegRfCh, channel);
    flushRx();
    ce(true);
    delayMicroseconds(kDwellUs);
    const bool hit = (readReg(kRegRpd) & 0x01) != 0;
    ce(false);
    return hit;
}

}  // namespace

void begin() {
    const hal::Nrf24Def& d = hal::board().nrf24;
    if (d.csn == hal::kNoPin || d.ce == hal::kNoPin) return;  // not wired on this board
    g_ce = d.ce;
    g_csn = d.csn;
    pinMode(g_csn, OUTPUT);
    digitalWrite(g_csn, HIGH);
    pinMode(g_ce, OUTPUT);
    digitalWrite(g_ce, LOW);
    g_spi = new SPIClass(arduinoBus(d.bus.host));
    g_spi->begin(d.bus.sck, d.bus.miso, d.bus.mosi, d.csn);

    radioInit();
    // Presence check: write a channel and read it back.
    writeReg(kRegRfCh, 0x4C);
    g_present = (readReg(kRegRfCh) == 0x4C);
    writeReg(kRegRfCh, 0x00);

    g_spectrum.reset();
    g_begun = true;
    MLOGI("nrf24", g_present ? "radio present: scanning 2.4 GHz" : "no radio on SPI (check wiring)");
}

void poll() {
    if (!g_begun || !g_present) return;
    for (int i = 0; i < kChansPerSweepStep; ++i) {
        const bool hit = measure(static_cast<uint8_t>(g_cursor));
        g_spectrum.sample(g_cursor, hit);
        if (++g_cursor >= kChannels) {
            g_cursor = 0;
            g_spectrum.decay();
            ++g_sweeps;
        }
    }
}

bool begun() { return g_begun; }
bool present() { return g_present; }
uint32_t sweeps() { return g_sweeps; }
const Spectrum& spectrum() { return g_spectrum; }

}  // namespace nrf24

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdNrf24(int argc, const char* const argv[], Output& out, void*) {
    (void)argc;
    (void)argv;
    if (!nrf24::begun()) {
        out.println("  nRF24 pins are not assigned on this board (planned on the C5)");
        return;
    }
    if (!nrf24::present()) {
        out.println("  no radio on SPI: check CE/CSN wiring and 3.3 V + the decoupling cap");
        return;
    }
    const nrf24::Spectrum& s = nrf24::spectrum();
    const int peak = s.peakChannel();
    out.printf("  sweeps %u, active channels %d\r\n", static_cast<unsigned>(nrf24::sweeps()),
               s.activeCount(1));
    if (peak < 0) {
        out.println("  no activity yet");
        return;
    }
    const int wifi = nrf24::Spectrum::wifiChannel(peak);
    out.printf("  busiest: channel %d (%d MHz)", peak, 2400 + peak);
    if (wifi > 0) out.printf(", overlaps Wi-Fi ch %d", wifi);
    out.printf(", level %u/255\r\n", s.level(peak));
}

class Nrf24Tool : public Tool {
public:
    const char* id() const override { return "nrf24"; }
    const char* title() const override { return "2.4 GHz"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapNrf24; }

    void begin(CommandTable& commands) override {
        nrf24::begin();
        commands.add({"nrf24", "", "Scan 2.4 GHz channel activity (nRF24 RPD)", cmdNrf24, this});
    }
    void loop() override { nrf24::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::Nrf24Tool;
MANTIS_TOOL(Nrf24Tool)
