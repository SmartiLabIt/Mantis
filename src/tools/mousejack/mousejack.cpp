// Mantis - tool "mousejack": wireless mouse/keyboard dongle detector. See mousejack.h.
//
// Promiscuous nRF24 capture: a 2-byte pseudo-preamble address with CRC disabled lets the radio hand
// up 32-byte candidates; a candidate is a real Enhanced ShockBurst packet only when the trailing
// CRC-16 computed over (5-byte address + 9-bit control + payload) matches. The bit layout below
// follows the common promiscuous-mode recipe and must be confirmed on hardware (the nRF24 goes on the
// C5); the CRC-16 and the device table it feeds are host-tested in lib/MantisCore.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mousejack.h"

#include <Arduino.h>

#include "core/log.h"
#include "core/tool.h"
#include "drivers/nrf24_radio.h"
#include "hal/hal.h"
#include "tools/link/link.h"  // the nRF24 is on the C5: the master drives it over the link

namespace mantis {

namespace mousejack {

namespace {

namespace rad = ::mantis::nrf24radio;

constexpr int kBandChannels = 126;    // nRF channels 0..125
constexpr uint32_t kHopMs = 15;       // dwell per channel before hopping
constexpr int kReadsPerPoll = 4;      // candidates drained per poll(): keeps each turn short

bool g_begun = false;
bool g_present = false;
bool g_running = false;
uint8_t g_channel = 2;
uint32_t g_lastHop = 0;
Registry g_registry;

void radioPromiscuous(uint8_t channel) {
    rad::ce(false);
    rad::writeReg(rad::kConfig, 0x00);    // power down, CRC off (EN_CRC bit clear)
    delay(2);
    rad::writeReg(rad::kEnAa, 0x00);      // no auto-ack
    rad::writeReg(rad::kEnRxaddr, 0x01);  // enable pipe 0
    rad::writeReg(rad::kSetupAw, 0x00);   // 2-byte address width (promiscuous-mode trick)
    rad::writeReg(rad::kRfSetup, 0x06);   // 1 Mbps
    rad::writeReg(rad::kRxPwP0, 32);      // 32-byte payload on pipe 0
    const uint8_t preamble[2] = {0x55, 0x00};
    rad::writeRegBuf(rad::kRxAddrP0, preamble, 2);
    rad::writeReg(rad::kRfCh, channel);
    rad::command(rad::kCmdFlushRx);
    rad::writeReg(rad::kStatus, 0x70);    // clear latched flags
    rad::writeReg(rad::kConfig, 0x03);    // PWR_UP | PRIM_RX, CRC off
    delay(2);
    rad::ce(true);                        // start RX
}

void validateAndRecord(const uint8_t* buf, uint8_t channel) {
    const uint8_t payloadLen = static_cast<uint8_t>(buf[5] >> 2);  // 6-bit ESB payload-length field
    if (payloadLen == 0 || payloadLen > 32) return;                // implausible
    // The CRC covers the 5-byte address + 9-bit packet-control field + payload; the 16-bit CRC follows.
    const size_t crcBits = 40u + 9u + static_cast<size_t>(payloadLen) * 8u;
    if (crcBits + 16u > 32u * 8u) return;  // the CRC would run past the 32-byte capture
    const uint16_t calc = crc16Bits(buf, crcBits);
    uint16_t given = 0;
    for (int i = 0; i < 16; ++i) {
        const size_t bitIdx = crcBits + static_cast<size_t>(i);
        const uint8_t bit = (buf[bitIdx >> 3] >> (7 - (bitIdx & 7))) & 1u;
        given = static_cast<uint16_t>((given << 1) | bit);
    }
    if (calc != given) return;                        // not a valid ESB packet: drop it
    g_registry.record(buf, channel, payloadLen);      // the address is the first 5 bytes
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
    MLOGI("mousejack", g_present ? "radio present (Mousejack detector ready)" : "no radio on SPI");
}

void start() {
    if (c5::available()) {  // ask the C5 to listen; it streams the device table back ~1x a second
        c5::mousejackStart();
        g_registry.reset();
        g_channel = 2;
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
    g_registry.reset();
    g_channel = 2;
    g_lastHop = millis();
    radioPromiscuous(g_channel);
    g_running = true;
}

void stop() {
    if (c5::available()) {
        c5::mousejackStop();
        g_running = false;
        return;
    }
    if (!g_running) return;
    g_running = false;
    rad::release(&stop);
}

bool running() { return g_running; }

void ingestSnapshot(bool present, uint8_t channel, const Device* devs, int n) {
    g_present = present;
    g_channel = channel;
    g_registry.load(devs, n);
}

void poll() {
    if (!g_running || c5::available()) return;  // on the master the C5 streams the devices; nothing local
    for (int i = 0; i < kReadsPerPoll; ++i) {
        const uint8_t status = rad::readReg(rad::kStatus);
        if ((status & rad::kStatusRxDr) == 0) break;  // RX FIFO empty
        uint8_t buf[32];
        rad::readRxPayload(buf, sizeof(buf));
        rad::writeReg(rad::kStatus, rad::kStatusRxDr);  // clear RX_DR
        validateAndRecord(buf, g_channel);
    }
    const uint32_t now = millis();
    if (now - g_lastHop >= kHopMs) {
        g_lastHop = now;
        g_channel = static_cast<uint8_t>((g_channel + 1) % kBandChannels);
        rad::ce(false);
        rad::writeReg(rad::kRfCh, g_channel);
        rad::command(rad::kCmdFlushRx);
        rad::ce(true);
    }
}

bool begun() { return g_begun; }
bool present() { return g_present; }
uint8_t channel() { return g_channel; }
const Registry& registry() { return g_registry; }

}  // namespace mousejack

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdMousejack(int argc, const char* const argv[], Output& out, void*) {
    if (!mousejack::begun()) {
        out.println("  nRF24 pins are not assigned on this board (planned on the C5)");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "stop")) {
        mousejack::stop();
        out.println("  stopped");
        return;
    }
    if (!mousejack::running()) mousejack::start();  // re-probes the radio (on the C5) before we report
    if (!mousejack::present()) {
        out.println("  no radio on SPI: check CE/CSN wiring and 3.3 V + the decoupling cap");
        return;
    }
    const mousejack::Registry& r = mousejack::registry();
    out.printf("  listening ch %u, %d device(s):\r\n", mousejack::channel(), r.count());
    for (int i = 0; i < r.count(); ++i) {
        const mousejack::Device& d = r.at(i);
        out.printf("   %02X:%02X:%02X:%02X:%02X  ch %u  %u pkt  len %u\r\n", d.address[0], d.address[1],
                   d.address[2], d.address[3], d.address[4], d.channel, d.packets, d.maxLen);
    }
    if (r.count() == 0) out.println("   none yet ('mousejack stop' to end)");
}

class MousejackTool : public Tool {
public:
    const char* id() const override { return "mousejack"; }
    const char* title() const override { return "Mousejack"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapNrf24; }

    void begin(CommandTable& commands) override {
        mousejack::begin();
        commands.add(
            {"mousejack", "[stop]", "Detect wireless mouse/keyboard dongles (nRF24)", cmdMousejack, this});
    }
    void loop() override { mousejack::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::MousejackTool;
MANTIS_TOOL(MousejackTool)
