// Mantis - tool "nrf24": 2.4 GHz activity view. See nrf24.h.
//
// Carrier-detect scanner: for each channel, enter RX briefly and read the Received Power Detector
// (set when a carrier above about -64 dBm was present), building a per-channel activity spectrum. The
// low-level SPI access and the one-owner arbiter are in drivers/nrf24_radio. The sweep runs a few
// channels per loop turn so it never blocks the UI.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "nrf24.h"

#include <Arduino.h>

#include "core/log.h"
#include "core/tool.h"
#include "drivers/nrf24_radio.h"
#include "hal/hal.h"

namespace mantis {

namespace nrf24 {

namespace {

namespace rad = ::mantis::nrf24radio;

constexpr int kDwellUs = 140;          // RX time per channel before reading the RPD (> ~130 us)
constexpr int kChansPerSweepStep = 6;  // channels measured per poll(): keeps each turn under ~1 ms

bool g_begun = false;
bool g_present = false;
bool g_running = false;
int g_cursor = 0;
uint32_t g_sweeps = 0;
Spectrum g_spectrum;

void radioInit() {
    rad::ce(false);
    rad::writeReg(rad::kConfig, 0x00);   // power down
    delay(5);
    rad::writeReg(rad::kEnAa, 0x00);     // no auto-ack
    rad::writeReg(rad::kRfSetup, 0x06);  // 1 Mbps, 0 dBm
    rad::writeReg(rad::kStatus, 0x70);   // clear latched flags
    rad::writeReg(rad::kConfig, 0x03);   // PWR_UP | PRIM_RX (CRC off: we only want carrier detect)
    delay(2);                            // power-up to standby
}

bool measure(uint8_t channel) {
    rad::ce(false);
    rad::writeReg(rad::kRfCh, channel);
    rad::command(rad::kCmdFlushRx);
    rad::ce(true);
    delayMicroseconds(kDwellUs);
    const bool hit = (rad::readReg(rad::kRpd) & 0x01) != 0;
    rad::ce(false);
    return hit;
}

}  // namespace

void begin() {
    if (!rad::begin()) return;  // no nRF24 pins on this board
    g_present = rad::present();
    g_begun = true;
    MLOGI("nrf24", g_present ? "radio present (2.4 GHz scanner ready)" : "no radio on SPI (check wiring)");
}

void start() {
    if (!g_begun || !g_present || g_running) return;
    rad::claim(&stop);
    radioInit();
    g_spectrum.reset();
    g_cursor = 0;
    g_sweeps = 0;
    g_running = true;
}

void stop() {
    if (!g_running) return;
    g_running = false;
    rad::release(&stop);
}

bool running() { return g_running; }

void poll() {
    if (!g_running) return;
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
    if (!nrf24::begun()) {
        out.println("  nRF24 pins are not assigned on this board (planned on the C5)");
        return;
    }
    if (!nrf24::present()) {
        out.println("  no radio on SPI: check CE/CSN wiring and 3.3 V + the decoupling cap");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "stop")) {
        nrf24::stop();
        out.println("  stopped");
        return;
    }
    if (!nrf24::running()) nrf24::start();
    const nrf24::Spectrum& s = nrf24::spectrum();
    const int peak = s.peakChannel();
    out.printf("  sweeps %u, active channels %d\r\n", static_cast<unsigned>(nrf24::sweeps()),
               s.activeCount(1));
    if (peak < 0) {
        out.println("  scanning... ('nrf24' again to refresh, 'nrf24 stop' to end)");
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
        commands.add({"nrf24", "[stop]", "Scan 2.4 GHz channel activity (nRF24 RPD)", cmdNrf24, this});
    }
    void loop() override { nrf24::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::Nrf24Tool;
MANTIS_TOOL(Nrf24Tool)
