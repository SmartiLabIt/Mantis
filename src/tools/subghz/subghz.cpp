// Mantis - tool "subghz": sub-GHz (CC1101) receiver, OOK capture and replay. See subghz.h.
//
// The CC1101 runs in asynchronous serial OOK mode: in RX it puts the demodulated on/off train on GDO0,
// which we capture as a mark/space microsecond list (like the IR receiver); in TX we drive GDO0 with the
// same list. The register set below is a 433.92 MHz ASK/OOK baseline; the frequency is computed from the
// 26 MHz crystal. Fixed-code decode/encode (EV1527 / PT2262) is in lib/MantisCore (mantis_subghz).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "subghz.h"

#include <Arduino.h>

#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "drivers/cc1101_radio.h"
#include "hal/hal.h"
#include "mantis_subghz.h"  // the pure OOK decode/encode core
#include "tools/link/link.h"  // the CC1101 is on the C5: the S3 proxies over the link, no local SPI

namespace mantis {

namespace subghztool {

namespace {

namespace cc = ::mantis::cc1101radio;
namespace ook = ::mantis::subghz;  // the MantisCore OOK core

constexpr uint32_t kDefaultFreqHz = 433920000;  // 433.92 MHz, the common ISM gate/garage band
constexpr uint32_t kXtalHz = 26000000;          // the CC1101 crystal on these modules

bool g_begun = false;
bool g_present = false;
uint32_t g_freqHz = kDefaultFreqHz;
uint16_t g_cap[kMaxEdges];
int g_capN = 0;

// Edge-capture buffer, filled from the GDO0 interrupt during learn().
volatile uint32_t g_lastEdge = 0;
volatile int g_edgeN = 0;
volatile uint16_t g_edges[kMaxEdges];

void IRAM_ATTR edgeIsr() {
    const uint32_t now = micros();
    const uint32_t d = now - g_lastEdge;
    g_lastEdge = now;
    if (g_edgeN < kMaxEdges) g_edges[g_edgeN++] = d > 65535u ? 65535u : static_cast<uint16_t>(d);
}

void stopOp() { cc::release(&stopOp); }  // arbiter stop: discrete ops claim/release within one call

// Merge sub-threshold pulses (demodulator glitches / noise fragments) into the neighbouring same-
// polarity pulse, so a noisy OOK capture still reads as the real frame and can decode/replay. A
// glitch is a short opposite-polarity blip inside a longer pulse; dropping it rejoins the two halves.
// Keeps an even (mark/space) count.
void deglitch(uint16_t* cap, int& n, uint16_t minUs) {
    int out = 0, i = 0;
    while (i < n) {
        if (cap[i] < minUs && out > 0 && i + 1 < n) {
            const uint32_t m = static_cast<uint32_t>(cap[out - 1]) + cap[i] + cap[i + 1];
            cap[out - 1] = m > 65535u ? 65535u : static_cast<uint16_t>(m);
            i += 2;
        } else {
            cap[out++] = cap[i++];
        }
    }
    if (out & 1) --out;
    n = out;
}

// Write the OOK baseline configuration and the frequency. SIDLE first; the synth auto-calibrates on the
// next RX/TX (MCSM0). PATABLE[0]=off, [1]=max so ASK keys between them (FREND0 = 0x11).
void applyConfig(uint32_t hz) {
    static const uint8_t reg[][2] = {
        {cc::kIOCFG2, 0x2E},    // GDO2 unused: tri-state
        {cc::kIOCFG0, 0x0D},    // GDO0 = asynchronous serial data
        {cc::kFIFOTHR, 0x47},  {cc::kPKTLEN, 0xFF},   {cc::kPKTCTRL1, 0x04},
        {cc::kPKTCTRL0, 0x32},  // asynchronous serial mode, no CRC
        // RX filter bandwidth ~270 kHz (CHANBW_E=1, CHANBW_M=2) and ~4.8 kbaud (DRATE_E=7): wide enough
        // for cheap remotes that sit ±100 kHz off their nominal band, and fast enough to pass a ~300 us
        // OOK base pulse whole instead of cutting it to fragments. (Was 58 kHz / ~1.2 kbaud = too tight.)
        {cc::kMDMCFG4, 0x67},   {cc::kMDMCFG3, 0x83},
        {cc::kMDMCFG2, 0x30},   // ASK/OOK, no sync word
        {cc::kMDMCFG1, 0x22},   {cc::kMDMCFG0, 0xF8},  {cc::kMCSM0, 0x18},
        {cc::kFOCCFG, 0x16},    {cc::kAGCCTRL2, 0x03}, {cc::kAGCCTRL1, 0x00}, {cc::kAGCCTRL0, 0x91},
        {cc::kFREND1, 0x56},    {cc::kFREND0, 0x11},   {cc::kFSCAL3, 0xE9},   {cc::kFSCAL2, 0x2A},
        {cc::kFSCAL1, 0x00},    {cc::kFSCAL0, 0x1F},   {cc::kTEST2, 0x81},    {cc::kTEST1, 0x35},
        {cc::kTEST0, 0x09},
    };
    cc::strobe(cc::kSIDLE);
    for (const auto& r : reg) cc::writeReg(r[0], r[1]);
    const uint32_t f = static_cast<uint32_t>(static_cast<uint64_t>(hz) * 65536u / kXtalHz);
    cc::writeReg(cc::kFREQ2, static_cast<uint8_t>((f >> 16) & 0xFF));
    cc::writeReg(cc::kFREQ1, static_cast<uint8_t>((f >> 8) & 0xFF));
    cc::writeReg(cc::kFREQ0, static_cast<uint8_t>(f & 0xFF));
    const uint8_t pa[2] = {0x00, 0xC0};  // OOK: index 0 off, index 1 full power
    cc::writeBurst(cc::kPatable, pa, 2);
}

void transmitRaw(const uint16_t* d, int n, uint32_t hz) {
    const int gdo0 = cc::gdo0Pin();
    if (gdo0 == hal::kNoPin || n <= 0) return;
    applyConfig(hz);
    pinMode(gdo0, OUTPUT);
    digitalWrite(gdo0, LOW);
    cc::strobe(cc::kSTX);         // enter async TX: GDO0 is now the data input the MCU drives
    delayMicroseconds(400);      // let the synth settle into TX
    for (int i = 0; i < n; ++i) {
        digitalWrite(gdo0, (i % 2) == 0 ? HIGH : LOW);  // even = mark (carrier on), odd = space
        const uint32_t t0 = micros();
        while (micros() - t0 < d[i]) { /* hold this mark/space */ }
    }
    digitalWrite(gdo0, LOW);
    cc::strobe(cc::kSIDLE);
    pinMode(gdo0, INPUT);
}

}  // namespace

void begin() {
    if (c5::available()) {  // the CC1101 is on the C5: the S3 drives it over the link, never local SPI
        g_begun = true;
        g_present = false;  // the C5 reports presence over the link (c5::subghzStatus().present)
        return;
    }
    g_begun = cc::begin();
    if (!g_begun) return;  // no CC1101 pins on this board (it is on the C5)
    g_present = cc::version() != 0x00 && cc::version() != 0xFF;
    MLOGI("subghz", g_present ? "CC1101 present (sub-GHz ready)" : "no CC1101 on SPI (check wiring)");
}

bool begun() { return g_begun; }
bool present() { return g_present; }
uint8_t version() { return cc::version(); }

uint32_t freqHz() { return g_freqHz; }
void setFreqHz(uint32_t hz) {
    if (hz < 300000000u) hz = 300000000u;
    if (hz > 928000000u) hz = 928000000u;
    g_freqHz = hz;
}

int rssiDbm() {
    if (!g_begun) return 0;
    cc::claim(&stopOp);
    applyConfig(g_freqHz);
    cc::strobe(cc::kSIDLE);
    cc::strobe(cc::kSRX);
    delay(5);  // let RX settle and the RSSI reading become valid
    const int dbm = cc::rssiDbm();
    cc::strobe(cc::kSIDLE);
    cc::release(&stopOp);
    return dbm;
}

// Common Sub-GHz remote frequencies (Hz) swept by the Frequency analyzer.
const uint32_t kScanFreqs[] = {
    300000000u, 303875000u, 315000000u, 318000000u, 330000000u,
    390000000u, 418000000u, 433920000u, 868350000u, 915000000u,
};

int scan(uint32_t* freqsOut, int8_t* rssiOut, int maxN) {
    if (!g_begun || !g_present) return 0;
    const uint32_t saved = g_freqHz;
    const int total = static_cast<int>(sizeof(kScanFreqs) / sizeof(kScanFreqs[0]));
    int n = 0;
    for (int i = 0; i < total && n < maxN; ++i) {
        setFreqHz(kScanFreqs[i]);
        freqsOut[n] = kScanFreqs[i];
        rssiOut[n] = static_cast<int8_t>(rssiDbm());  // applies the freq, enters RX, reads RSSI
        ++n;
    }
    setFreqHz(saved);
    return n;
}

int learn(uint32_t ms) {
    if (!g_begun) return 0;
    const int gdo0 = cc::gdo0Pin();
    if (gdo0 == hal::kNoPin) return 0;
    cc::claim(&stopOp);
    applyConfig(g_freqHz);
    pinMode(gdo0, INPUT);
    cc::strobe(cc::kSIDLE);
    cc::strobe(cc::kSRX);  // GDO0 now carries the demodulated OOK
    delay(1);
    g_edgeN = 0;
    g_lastEdge = micros();
    attachInterrupt(digitalPinToInterrupt(gdo0), edgeIsr, CHANGE);
    const uint32_t start = millis();
    while (millis() - start < ms) {
        if (g_edgeN > 8 && (micros() - g_lastEdge) > 15000u) break;  // frame ended: a 15 ms idle gap
        delay(1);
    }
    detachInterrupt(digitalPinToInterrupt(gdo0));
    cc::strobe(cc::kSIDLE);
    cc::release(&stopOp);
    // Drop the leading idle gap (edge 0 is the silence before the first mark), keep an even count.
    int out = 0;
    for (int i = 1; i < g_edgeN && out < kMaxEdges; ++i) g_cap[out++] = g_edges[i];
    if (out & 1) --out;  // the decode/replay works on mark/space pairs
    g_capN = out;
    deglitch(g_cap, g_capN, 60);  // merge sub-60us demodulator glitches so the frame reads cleanly
    return g_capN;
}

bool decodeLast(uint32_t& code, int& bits) {
    if (g_capN < 12) return false;
    // Robust base pulse: a histogram of edge widths in 32 us bins. The base is the shortest bin that is
    // well populated, so a one-off demodulator glitch at the lead-in does not set a far-too-short base
    // (the old code used the plain minimum and a single 26 us noise spike broke every decode).
    int hist[64] = {0};
    for (int i = 0; i < g_capN; ++i) {
        const int b = g_cap[i] >> 5;  // / 32 us
        if (b < 64) hist[b]++;
    }
    int baseBin = -1;
    for (int b = 2; b < 64; ++b)
        if (hist[b] >= 4) {  // skip bins 0-1 (< 64 us = noise); need a few hits to count as the base
            baseBin = b;
            break;
        }
    if (baseBin < 0) return false;
    const uint16_t te = static_cast<uint16_t>(baseBin * 32 + 16);
    const uint16_t syncMin = static_cast<uint16_t>(te * 10 > 65535 ? 65535 : te * 10);

    // A held remote repeats the frame, so decode ONE clean frame: the pulses between two sync gaps
    // (a long low at an odd index). This skips the noisy lead-in and the inter-frame gaps entirely.
    int s1 = -1, s2 = -1;
    for (int i = 1; i < g_capN; i += 2) {
        if (g_cap[i] >= syncMin) {
            if (s1 < 0) s1 = i;
            else {
                s2 = i;
                break;
            }
        }
    }
    if (s1 >= 0 && s2 >= 0) {
        const int flen = s2 - s1;  // even: the mark after sync1 through the sync2 space (last pair = sync)
        if (flen >= 10 && (flen % 2) == 0) return ook::ookDecode(&g_cap[s1 + 1], flen, code, bits);
    }
    // Fallback: one frame from the start up to and including the first sync.
    if (s1 >= 5) return ook::ookDecode(g_cap, s1 + 1, code, bits);
    return false;
}

bool transmit() {
    if (!g_begun || g_capN == 0) return false;
    cc::claim(&stopOp);
    for (int rep = 0; rep < 3; ++rep) {  // a few repeats, as a remote sends on a key press
        transmitRaw(g_cap, g_capN, g_freqHz);
        if (rep < 2) delay(20);
    }
    cc::release(&stopOp);
    MLOGI("subghz", "replayed %d edges x3", g_capN);
    return true;
}

bool transmitCode(uint32_t code, int bits) {
    if (!g_begun || bits < 1 || bits > 32) return false;
    const int n = ook::ookEncode(code, bits, g_cap, kMaxEdges);
    if (n < 0) return false;
    g_capN = n;
    cc::claim(&stopOp);
    for (int rep = 0; rep < 5; ++rep) {  // fixed codes: send the frame several times
        transmitRaw(g_cap, g_capN, g_freqHz);
        if (rep < 4) delay(20);
    }
    cc::release(&stopOp);
    MLOGI("subghz", "sent code 0x%lX (%d bits) x5", static_cast<unsigned long>(code), bits);
    return true;
}

int captureLen() { return g_capN; }
const uint16_t* captureData() { return g_cap; }
void clearCapture() { g_capN = 0; }

void loadCapture(int offset, const uint16_t* edges, int n) {
    if (offset <= 0) {  // a fresh signal starts at offset 0
        g_capN = 0;
        offset = 0;
    }
    for (int i = 0; i < n && offset + i < kMaxEdges; ++i) g_cap[offset + i] = edges[i];
    int end = offset + n;
    if (end > kMaxEdges) end = kMaxEdges;
    if (end > g_capN) g_capN = end;
}

}  // namespace subghztool

// ---- console ----------------------------------------------------------------------------------

namespace {

namespace cc = ::mantis::cc1101radio;

void probeRadio(Output& out, int count) {
    if (count < 1) count = 1;
    if (count > 32) count = 32;
    cc::claim(nullptr);
    cc::reset();
    int good = 0;
    for (int i = 0; i < count; ++i) {
        const uint8_t ver = cc::readStatus(cc::kVERSION);
        const uint8_t part = cc::readStatus(cc::kPARTNUM);
        const uint8_t marc = cc::readStatus(cc::kMARCSTATE);
        const bool ok = ver != 0x00 && ver != 0xFF;
        if (ok) ++good;
        out.printf("  [%d] VERSION=0x%02X PARTNUM=0x%02X MARCSTATE=0x%02X %s\r\n", i, ver, part, marc,
                   ok ? "OK" : "--");
    }
    cc::release(nullptr);
    out.printf("  %d/%d read-backs answered\r\n", good, count);
    if (good == count) out.println("  -> CC1101 responds: SPI and power are solid");
    else if (good == 0) out.println("  -> no response on SPI (CSN 7, GDO0 26, 3.3 V, 10k pull-up on CSN)");
    else out.println("  -> intermittent: signal integrity / add a decoupling cap on VCC");
}

// True if two GPIOs are shorted together: drive one and see whether the other tracks it against an
// opposing internal pull. Tested both ways by the caller, so an external pull-up on one pin (CSN's 10k)
// does not hide a real short. Leaves both pins as inputs.
bool pinsShorted(int drv, int lis) {
    pinMode(drv, OUTPUT);
    pinMode(lis, INPUT_PULLDOWN);
    digitalWrite(drv, HIGH);
    delayMicroseconds(300);
    const bool hiTracks = digitalRead(lis) == HIGH;  // listener forced high despite its pull-down
    pinMode(lis, INPUT_PULLUP);
    digitalWrite(drv, LOW);
    delayMicroseconds(300);
    const bool loTracks = digitalRead(lis) == LOW;  // listener forced low despite its pull-up
    pinMode(drv, INPUT);
    pinMode(lis, INPUT);
    return hiTracks && loTracks;
}

void cmdSubghz(int argc, const char* const argv[], Output& out, void*) {
    using namespace mantis::subghztool;
    if (!begun()) {
        out.println("  CC1101 pins are not assigned on this board (the radio is on the C5)");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "probe")) {
        probeRadio(out, (argc >= 3) ? static_cast<int>(strtol(argv[2], nullptr, 10)) : 8);
        return;
    }
    if (argc >= 3 && equalsIgnoreCase(argv[1], "freq")) {
        const double mhz = strtod(argv[2], nullptr);
        if (mhz < 300.0 || mhz > 928.0) {
            out.println("  give a frequency in MHz, 300-928 (e.g. 433.92, 315, 868.3)");
            return;
        }
        setFreqHz(static_cast<uint32_t>(mhz * 1000000.0));
        out.printf("  frequency set to %.3f MHz\r\n", freqHz() / 1000000.0);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "rssi")) {
        if (!present()) { out.println("  no CC1101 on SPI ('subghz probe')"); return; }
        out.printf("  RSSI at %.3f MHz: %d dBm\r\n", freqHz() / 1000000.0, rssiDbm());
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "learn")) {
        if (!present()) { out.println("  no CC1101 on SPI ('subghz probe')"); return; }
        const uint32_t ms = (argc >= 3) ? static_cast<uint32_t>(strtol(argv[2], nullptr, 10)) : 5000;
        out.printf("  listening %lu ms at %.3f MHz - press a remote...\r\n", static_cast<unsigned long>(ms),
                   freqHz() / 1000000.0);
        const int n = learn(ms);
        if (n == 0) { out.println("  nothing captured (wrong frequency? out of range?)"); return; }
        out.printf("  captured %d edges:", n);
        const uint16_t* d = captureData();
        for (int i = 0; i < n && i < 40; ++i) out.printf(" %u", static_cast<unsigned>(d[i]));
        out.println(n > 40 ? " ..." : "");
        uint32_t code = 0;
        int bits = 0;
        if (decodeLast(code, bits))
            out.printf("  decoded: EV1527/PT2262 code 0x%lX, %d bits\r\n", static_cast<unsigned long>(code),
                       bits);
        else
            out.println("  (no fixed-code frame recognised - raw replay still works with 'subghz send')");
        return;
    }
    if (argc >= 4 && equalsIgnoreCase(argv[1], "send")) {  // send <hexcode> <bits>
        const uint32_t code = static_cast<uint32_t>(strtoul(argv[2], nullptr, 0));
        const int bits = static_cast<int>(strtol(argv[3], nullptr, 10));
        out.printf("  sending code 0x%lX (%d bits) at %.3f MHz...\r\n", static_cast<unsigned long>(code),
                   bits, freqHz() / 1000000.0);
        out.println(transmitCode(code, bits) ? "  sent" : "  send failed (bits 1-32?)");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "send")) {  // replay the raw capture
        if (captureLen() == 0) { out.println("  nothing to send - 'subghz learn' first"); return; }
        out.printf("  replaying %d edges at %.3f MHz...\r\n", captureLen(), freqHz() / 1000000.0);
        out.println(transmit() ? "  sent" : "  send failed");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "dump")) {
        const int n = captureLen();
        const uint16_t* d = captureData();
        out.printf("  %d edges:", n);
        for (int i = 0; i < n; ++i) out.printf(" %u", static_cast<unsigned>(d[i]));
        out.println("");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "pins")) {
        // Look for a solder/wire bridge between the CC1101's pins and the shared bus lines. IO7 (CSN)
        // sits between IO8 (MOSI) and IO9 (SCK) on the C5 header, so a bridge there corrupts the clock
        // or data for every device on the bus while leaving MISO clean - exactly what we see.
        const int pins[5] = {1, 7, 8, 9, 26};
        const char* nm[5] = {"MISO/IO1", "CSN/IO7", "MOSI/IO8", "SCK/IO9", "GDO0/IO26"};
        int found = 0;
        for (int i = 0; i < 5; ++i)
            for (int j = i + 1; j < 5; ++j)
                if (pinsShorted(pins[i], pins[j]) || pinsShorted(pins[j], pins[i])) {
                    out.printf("  SHORT: %s <-> %s\r\n", nm[i], nm[j]);
                    ++found;
                }
        for (int i = 0; i < 5; ++i) pinMode(pins[i], INPUT);
        out.printf(found ? "  %d short(s) found - fix these before anything else\r\n"
                         : "  no shorts between IO1/7/8/9/26\r\n",
                   found);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "bus")) {
        // Deselect every device on the shared FSPI bus, then read the MISO line. No device should drive
        // it when all are deselected: a short shows as a stuck level; silence under load points at power
        // or the SCK/MOSI lines. Distinguishes a wiring short from the devices simply not answering.
        const hal::BoardDef& b = hal::board();
        const int miso = b.cc1101.bus.miso;
        const int cspins[3] = {b.cc1101.csn, b.nrf24.csn, b.ethernet.cs};
        for (int i = 0; i < 3; ++i)
            if (cspins[i] != hal::kNoPin) {
                pinMode(cspins[i], OUTPUT);
                digitalWrite(cspins[i], HIGH);
            }
        delay(2);
        pinMode(miso, INPUT_PULLUP);
        delay(2);
        const int up = digitalRead(miso);
        pinMode(miso, INPUT_PULLDOWN);
        delay(2);
        const int down = digitalRead(miso);
        pinMode(miso, INPUT);
        out.printf("  shared MISO = IO%d; all CS high -> pull-up reads %d, pull-down reads %d\r\n", miso,
                   up, down);
        if (up == 0)
            out.println("  -> MISO stuck LOW despite the pull-up: a short to GND, or a device still driving "
                        "it (a CSN not reaching its chip). This alone kills the whole bus.");
        else if (down == 1)
            out.println("  -> MISO stuck HIGH: a short to 3V3 on the MISO line.");
        else
            out.println("  -> MISO floats (normal when deselected): no short. The chips stay silent when "
                        "selected, so suspect the shared 3V3 power or the SCK/MOSI lines reaching them.");
        return;
    }
    out.printf("  CC1101 %s, VERSION 0x%02X, frequency %.3f MHz, last capture %d edges\r\n",
               present() ? "present" : "not responding", version(), freqHz() / 1000000.0, captureLen());
    if (present()) out.printf("  RSSI now: %d dBm\r\n", rssiDbm());
    out.println("  subghz [probe | freq <MHz> | rssi | learn [ms] | send [<hex> <bits>] | dump]");
}

class SubghzTool : public Tool {
public:
    const char* id() const override { return "subghz"; }
    const char* title() const override { return "Sub-GHz"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapSubghz; }

    void begin(CommandTable& commands) override {
        subghztool::begin();
        commands.add({"subghz", "[probe | freq <MHz> | rssi | learn | send | dump]",
                      "Sub-GHz CC1101: receive, capture and replay your own OOK remotes", cmdSubghz, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::SubghzTool;
MANTIS_TOOL(SubghzTool)
