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

#include <cstdlib>

#include "core/log.h"
#include "core/tool.h"
#include "drivers/nrf24_radio.h"
#include "hal/hal.h"
#include "tools/link/link.h"  // the nRF24 is on the C5: the master drives it over the link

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
    if (c5::available()) {  // the radio is on the C5: proxy over the link, ingest the C5's snapshots
        g_begun = true;
        g_present = true;  // assume present until a snapshot from the C5 says otherwise
        return;
    }
    if (!rad::begin()) return;  // no nRF24 pins on this board
    g_present = rad::present();
    g_begun = true;
    MLOGI("nrf24", g_present ? "radio present (2.4 GHz scanner ready)" : "no radio on SPI (check wiring)");
}

void start() {
    if (c5::available()) {  // ask the C5 to sweep; it streams the spectrum back ~1x a second
        c5::nrf24Start();
        g_spectrum.reset();
        g_sweeps = 0;
        g_running = true;
        return;
    }
    if (!g_begun || g_running) return;
    rad::claim(&stop);
    g_present = rad::present();  // re-probe now we own the bus: the boot probe can miss a slow VCC ramp
    if (!g_present) {
        rad::release(&stop);
        return;
    }
    radioInit();
    g_spectrum.reset();
    g_cursor = 0;
    g_sweeps = 0;
    g_running = true;
}

void stop() {
    if (c5::available()) {
        c5::nrf24Stop();
        g_running = false;
        return;
    }
    if (!g_running) return;
    g_running = false;
    rad::release(&stop);
}

bool running() { return g_running; }

void ingestSnapshot(bool present, uint32_t sweeps, const uint8_t* levels) {
    g_present = present;
    g_sweeps = sweeps;
    g_spectrum.loadLevels(levels);
}

void poll() {
    if (!g_running || c5::available()) return;  // on the master the C5 streams the spectrum; nothing local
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

namespace rad = ::mantis::nrf24radio;

// Raw register read-back, repeated, bypassing the cached boot probe. RF_CH is written then read back
// (0x4C means the read path works); STATUS and CONFIG are dumped too. Claims the bus first, which
// deselects the W5500 on the shared SPI host. Local only (the radio is on the C5: use 'c5 nrf24 probe').
void probeRadio(Output& out, int count) {
    if (count < 1) count = 1;
    if (count > 32) count = 32;
    nrf24::stop();
    rad::claim(&nrf24::stop);  // take the shared bus (brings the W5500 down / deselects its CS)
    int good = 0;
    for (int i = 0; i < count; ++i) {
        rad::writeReg(rad::kRfCh, 0x4C);
        const uint8_t rb = rad::readReg(rad::kRfCh);
        const uint8_t status = rad::command(0xFF);  // NOP -> STATUS
        const uint8_t config = rad::readReg(rad::kConfig);
        if (rb == 0x4C) ++good;
        out.printf("  [%d] RF_CH=0x%02X status=0x%02X config=0x%02X %s\r\n", i, rb, status, config,
                   rb == 0x4C ? "OK" : "--");
    }
    rad::writeReg(rad::kRfCh, 0x00);
    rad::release(&nrf24::stop);
    out.printf("  %d/%d read-backs matched\r\n", good, count);
    if (good == count) out.println("  -> nRF24 responds: SPI and power are solid");
    else if (good == 0) out.println("  -> no response on SPI (CSN 4, CE 3, 3.3 V)");
    else out.println("  -> intermittent: signal integrity / add a decoupling cap on VCC");
}

void cmdNrf24(int argc, const char* const argv[], Output& out, void*) {
    if (!nrf24::begun()) {
        out.println("  nRF24 pins are not assigned on this board (planned on the C5)");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "probe")) {
        if (c5::available()) {
            out.println("  the nRF24 is on the C5: run 'c5 nrf24 probe'");
            return;
        }
        probeRadio(out, (argc >= 3) ? static_cast<int>(strtol(argv[2], nullptr, 10)) : 8);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "stop")) {
        nrf24::stop();
        out.println("  stopped");
        return;
    }
    if (!nrf24::running()) nrf24::start();  // re-probes the radio (on the C5) before we report
    if (!nrf24::present()) {
        out.println("  no radio on SPI: check CE/CSN wiring and 3.3 V + the decoupling cap");
        out.println("  ('nrf24 probe [n]' re-tests the SPI read-back directly)");
        return;
    }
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
        commands.add(
            {"nrf24", "[stop | probe [n]]", "Scan 2.4 GHz channel activity (nRF24 RPD)", cmdNrf24, this});
    }
    void loop() override { nrf24::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::Nrf24Tool;
MANTIS_TOOL(Nrf24Tool)
