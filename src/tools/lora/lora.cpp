// Mantis - tool "lora": Semtech SX1262 long-range radio (Core1262-868M), on the ESP32-C5. See lora.h.
//
// The SX1262 shares the C5's one FSPI bus with the W5500, the nRF24 and the CC1101 (one owner at a time);
// it is driven from the S3 over the link. The console commands here are the bench bring-up (probe the
// SPI, lock the oscillator, read RSSI) and run the 868 activity monitor locally; the S3 drives the same
// monitor with a screen via `c5 lora …` / the link. Responsible use: licensed/ISM, own mesh + passive
// detection only - no jamming, flooding or spoofing; respect the ~1% 868 duty cycle.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "lora.h"

#include <Arduino.h>

#include <cstdlib>

#include "core/log.h"
#include "core/tool.h"
#include "drivers/sx1262_radio.h"
#include "hal/hal.h"
#include "tools/link/link.h"  // c5::available() - on the S3 the radio is on the C5 (drive it over the link)

namespace mantis {

// ---- LoRa activity monitor + packet sniffer (public API in lora.h) ----------------------------
namespace loratool {

namespace {

namespace sx = ::mantis::sx1262radio;

constexpr int kRing = 64;  // RSSI samples kept for the rolling floor/peak and the busy ratio

enum class Mode { Off, Monitor, Sniff };
Mode g_mode = Mode::Off;
uint32_t g_freqHz = 868300000u;  // a common EU868 channel
bool g_present = false;

// monitor
int8_t g_ring[kRing];
int g_ringN = 0, g_ringHead = 0;
int g_rssiNow = 0, g_rssiFloor = 0, g_rssiPeak = -128, g_busyPct = 0;
uint32_t g_monPackets = 0;
int g_monLastRssi = 0, g_monLastSnr = 0;
uint32_t g_lastSampleMs = 0;

// sniffer
uint8_t g_sniffSf = 7, g_sniffBw = sx::kLoraBw125, g_sniffSync = 0x12;
uint32_t g_sniffCount = 0, g_sniffSeq = 0;  // total captured / increments on each new packet
uint8_t g_pkt[255];
uint8_t g_pktLen = 0;
int g_pktRssi = 0, g_pktSnr = 0;
bool g_pktCrcOk = true;

// Image-calibration band bytes (datasheet), by frequency; default the 863-870 MHz band.
void imageBytes(uint32_t hz, uint8_t& f1, uint8_t& f2) {
    const double mhz = hz / 1000000.0;
    if (mhz >= 902) { f1 = 0xE1; f2 = 0xE9; }
    else if (mhz < 440) { f1 = 0x6B; f2 = 0x6F; }
    else if (mhz < 510) { f1 = 0x75; f2 = 0x81; }
    else if (mhz < 790) { f1 = 0xC1; f2 = 0xC5; }
    else { f1 = 0xD7; f2 = 0xDB; }
}

// The bus arbiter calls this when another radio (W5500 / nRF24 / CC1101) takes the shared SPI host:
// just mark us stopped - the bus is already being handed over, so do not touch SPI here.
void onYield() { g_mode = Mode::Off; }

// Shared RF bring-up to a frequency: take the bus, TCXO on, LoRa packet type, set frequency, image cal.
void setupRf(uint32_t hz) {
    sx::claim(&onYield);  // idempotent if we already hold the bus
    g_present = sx::present();
    sx::setDio3AsTcxoCtrl(sx::kTcxo1_8V, 0x000140);  // 1.8 V TCXO (validated)
    sx::clearDeviceErrors();
    sx::setPacketTypeLora();
    sx::setRfFrequency(hz);
    uint8_t f1, f2;
    imageBytes(hz, f1, f2);
    sx::calibrateImage(f1, f2);
}

void stopRadio() {
    if (g_mode == Mode::Off) return;
    sx::setRxen(false);
    const uint8_t rc = sx::kStandbyRc;
    sx::command(sx::kCmdSetStandby, &rc, 1);  // low-power standby
    sx::release(&onYield);                    // free the shared bus
    g_mode = Mode::Off;
}

}  // namespace

void begin() {
    if (c5::available()) return;  // on the S3 the radio is on the C5: proxy over the link, no local SPI
    sx::begin();
    g_present = sx::detected();
}

bool detected() { return sx::detected(); }
uint32_t freqHz() { return g_freqHz; }

void monStart(uint32_t hz) {
    g_freqHz = hz;
    setupRf(hz);
    sx::setModulationParamsLora(sx::kLoraSf7, sx::kLoraBw125, sx::kLoraCr45, 0x00);
    sx::setDioIrqParams(sx::kIrqRxDone, sx::kIrqRxDone, 0, 0);
    sx::clearIrqStatus(0xFFFF);
    sx::setRxen(true);        // antenna RF switch to RX
    sx::setRx(0xFFFFFF);      // continuous RX
    g_ringN = 0;
    g_ringHead = 0;
    g_rssiNow = 0;
    g_rssiFloor = 0;
    g_rssiPeak = -128;
    g_busyPct = 0;
    g_monPackets = 0;
    g_monLastRssi = 0;
    g_monLastSnr = 0;
    g_lastSampleMs = 0;
    g_mode = Mode::Monitor;
}

void sniffStart(uint32_t hz, uint8_t sf, uint8_t bw, uint8_t sync) {
    if (sf < 5) sf = 5;
    if (sf > 12) sf = 12;
    g_freqHz = hz;
    g_sniffSf = sf;
    g_sniffBw = bw;
    g_sniffSync = sync;
    setupRf(hz);
    const uint8_t ldro = (sf >= 11) ? 1 : 0;
    sx::setModulationParamsLora(sf, bw, sx::kLoraCr45, ldro);
    sx::setPacketParamsLora(8, 1 /*explicit header*/, 255, 1 /*CRC on*/, 0 /*std IQ*/);
    sx::setSyncWordLora(sync);
    sx::setBufferBaseAddress(0, 0);
    sx::setDioIrqParams(sx::kIrqRxDone | sx::kIrqCrcErr | sx::kIrqHeaderErr,
                        sx::kIrqRxDone | sx::kIrqCrcErr | sx::kIrqHeaderErr, 0, 0);
    sx::clearIrqStatus(0xFFFF);
    sx::setRxen(true);
    sx::setRx(0xFFFFFF);
    g_sniffCount = 0;
    g_sniffSeq = 0;
    g_pktLen = 0;
    g_pktRssi = 0;
    g_pktSnr = 0;
    g_pktCrcOk = true;
    g_mode = Mode::Sniff;
}

void setFreqHz(uint32_t hz) {
    if (hz < 150000000u) hz = 150000000u;
    if (hz > 960000000u) hz = 960000000u;
    if (g_mode == Mode::Monitor) monStart(hz);             // retune in place
    else if (g_mode == Mode::Sniff) sniffStart(hz, g_sniffSf, g_sniffBw, g_sniffSync);
    else g_freqHz = hz;
}

void monStop() { if (g_mode == Mode::Monitor) stopRadio(); }
void sniffStop() { if (g_mode == Mode::Sniff) stopRadio(); }

void poll() {
    if (g_mode == Mode::Monitor) {
        const uint32_t now = millis();
        if (now - g_lastSampleMs < 120) return;  // ~8 samples a second; non-blocking
        g_lastSampleMs = now;
        const int r = sx::rssiInstDbm();
        // Skip invalid / not-yet-settled reads (~-127 dBm, bottom of scale) or they pin the floor low.
        if (r > -125) {
            g_rssiNow = r;
            g_ring[g_ringHead] = static_cast<int8_t>(r);
            g_ringHead = (g_ringHead + 1) % kRing;
            if (g_ringN < kRing) ++g_ringN;
            int mn = 127, mx = -128;
            for (int i = 0; i < g_ringN; ++i) {
                const int v = g_ring[i];
                if (v < mn) mn = v;
                if (v > mx) mx = v;
            }
            g_rssiFloor = mn;
            g_rssiPeak = mx;
            const int thr = mn + 8;  // 8 dB over the noise floor = "activity"
            int busy = 0;
            for (int i = 0; i < g_ringN; ++i)
                if (g_ring[i] > thr) ++busy;
            g_busyPct = g_ringN ? busy * 100 / g_ringN : 0;
        }
        if (sx::getIrqStatus() & sx::kIrqRxDone) {
            ++g_monPackets;
            sx::getPacketStatusLora(g_monLastRssi, g_monLastSnr);
            sx::clearIrqStatus(0xFFFF);
        }
    } else if (g_mode == Mode::Sniff) {
        const uint16_t irq = sx::getIrqStatus();
        if (irq & (sx::kIrqRxDone | sx::kIrqCrcErr)) {
            g_pktLen = sx::readRxPacket(g_pkt, sizeof(g_pkt));
            sx::getPacketStatusLora(g_pktRssi, g_pktSnr);
            g_pktCrcOk = (irq & sx::kIrqCrcErr) == 0;
            ++g_sniffCount;
            ++g_sniffSeq;
            sx::clearIrqStatus(0xFFFF);
        } else if (irq & sx::kIrqHeaderErr) {
            sx::clearIrqStatus(0xFFFF);
        }
    }
}

bool monRunning() { return g_mode == Mode::Monitor; }
bool sniffRunning() { return g_mode == Mode::Sniff; }
bool present() { return g_present; }
int rssiNow() { return g_rssiNow; }
int rssiFloor() { return g_rssiFloor; }
int rssiPeak() { return g_rssiPeak; }
int busyPct() { return g_busyPct; }
uint32_t packets() { return g_monPackets; }
int lastPktRssi() { return g_monLastRssi; }
int lastPktSnr() { return g_monLastSnr; }

uint8_t sniffSf() { return g_sniffSf; }
uint8_t sniffBw() { return g_sniffBw; }
uint8_t sniffSync() { return g_sniffSync; }
uint32_t sniffCount() { return g_sniffCount; }
uint32_t sniffSeq() { return g_sniffSeq; }
const uint8_t* sniffPkt() { return g_pkt; }
uint8_t sniffPktLen() { return g_pktLen; }
int sniffPktRssi() { return g_pktRssi; }
int sniffPktSnr() { return g_pktSnr; }
bool sniffPktCrcOk() { return g_pktCrcOk; }

}  // namespace loratool

// ---- console ----------------------------------------------------------------------------------
namespace {

namespace sx = ::mantis::sx1262radio;

// Read a register back N times to confirm the SPI link and power are solid (like `subghz probe`).
void probeRadio(Output& out, int count) {
    if (count < 1) count = 1;
    if (count > 32) count = 32;
    sx::claim(nullptr);
    sx::reset();  // a no-op when NRESET is tied to the board EN (our C5 wiring)
    int good = 0;
    for (int i = 0; i < count; ++i) {
        const bool ok = sx::present();
        uint8_t rb[2];
        sx::lastReadback(rb);
        if (ok) ++good;
        out.printf("  [%d] write 0xABCD -> read 0x%02X%02X  status=0x%02X  %s\r\n", i, rb[0], rb[1],
                   sx::lastStatus(), ok ? "OK" : "--");
    }
    const uint16_t errs = sx::getDeviceErrors();
    sx::release(nullptr);
    out.printf("  %d/%d SPI read-backs matched; device errors 0x%04X\r\n", good, count, errs);
    if (good == count)
        out.println("  -> SX1262 responds: SPI and power are solid");
    else if (good == 0)
        out.println("  -> no response (check NSS 27, SCK 9, MOSI 8, MISO 1, 3.3 V; a BUSY stuck high on "
                    "IO2 means the chip is unpowered or held in reset)");
    else
        out.println("  -> intermittent: signal integrity / add a decoupling cap on VCC");
}

// True if two GPIOs are shorted: drive one and see whether the other tracks it against an opposing
// internal pull. Only MCU-driven / passive pins are tested this way - never a module output (BUSY, DIO1),
// to avoid driving against the chip. Leaves both pins as inputs.
bool pinsShorted(int drv, int lis) {
    pinMode(drv, OUTPUT);
    pinMode(lis, INPUT_PULLDOWN);
    digitalWrite(drv, HIGH);
    delayMicroseconds(300);
    const bool hiTracks = digitalRead(lis) == HIGH;
    pinMode(lis, INPUT_PULLUP);
    digitalWrite(drv, LOW);
    delayMicroseconds(300);
    const bool loTracks = digitalRead(lis) == LOW;
    pinMode(drv, INPUT);
    pinMode(lis, INPUT);
    return hiTracks && loTracks;
}

void cmdLora(int argc, const char* const argv[], Output& out, void*) {
    if (!sx::available()) {
        out.println("  LoRa pins are not assigned on this board (the radio is on the C5)");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "probe")) {
        probeRadio(out, (argc >= 3) ? static_cast<int>(strtol(argv[2], nullptr, 10)) : 8);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "osc")) {
        // Bring the oscillator up through the TCXO on DIO3 and see whether it locks. Sweep the voltage
        // (lora osc 1600/1700/1800/2200/2400/2700/3000/3300) until XOSC_START_ERR clears and the chip
        // reaches STDBY_XOSC - that is the correct TCXO voltage for this module.
        const int mv = (argc >= 3) ? static_cast<int>(strtol(argv[2], nullptr, 10)) : 1800;
        struct VT { int mv; uint8_t code; };
        static const VT kV[] = {{1600, sx::kTcxo1_6V}, {1700, sx::kTcxo1_7V}, {1800, sx::kTcxo1_8V},
                                {2200, sx::kTcxo2_2V}, {2400, sx::kTcxo2_4V}, {2700, sx::kTcxo2_7V},
                                {3000, sx::kTcxo3_0V}, {3300, sx::kTcxo3_3V}};
        uint8_t code = sx::kTcxo1_8V;
        int bestMv = 1800, bestD = 1000000;
        for (const VT& v : kV) {
            const int d = abs(v.mv - mv);
            if (d < bestD) { bestD = d; code = v.code; bestMv = v.mv; }
        }
        sx::claim(nullptr);
        const uint8_t rc = sx::kStandbyRc;
        sx::command(sx::kCmdSetStandby, &rc, 1);
        sx::setDio3AsTcxoCtrl(code, 0x000140);  // ~5 ms TCXO settle (15.625 us steps)
        sx::clearDeviceErrors();
        sx::calibrate(0x7F);  // starts the XOSC via the TCXO and recalibrates every block
        delay(10);
        const uint8_t xosc = sx::kStandbyXosc;
        sx::command(sx::kCmdSetStandby, &xosc, 1);
        delay(3);
        const uint16_t errs = sx::getDeviceErrors();
        const uint8_t st = sx::getStatus();
        sx::release(nullptr);
        const int mode = (st >> 4) & 0x07;
        out.printf("  TCXO %d mV (code 0x%02X): device errors 0x%04X, status 0x%02X (chip mode %d)\r\n",
                   bestMv, code, errs, st, mode);
        if ((errs & sx::kErrXoscStart) == 0 && mode == 3)
            out.printf("  -> XOSC locked: TCXO voltage %d mV is correct\r\n", bestMv);
        else if (errs & sx::kErrXoscStart)
            out.println("  -> XOSC_START_ERR still set: wrong TCXO voltage - try another "
                        "(lora osc 1700 / 2200 / 3300 ...)");
        else
            out.printf("  -> no XOSC error but chip mode is %d, not 3 (STDBY_XOSC): re-check\r\n", mode);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "rssi")) {
        // Passive RX at a LoRa frequency and read the instantaneous RSSI - the core of the 868 activity
        // monitor, and the HW test of the PLL lock + the antenna RF switch (RXEN). No transmit.
        const double mhz = (argc >= 3) ? strtod(argv[2], nullptr) : 868.0;
        if (mhz < 150.0 || mhz > 960.0) {
            out.println("  give a frequency in MHz, 150-960 (e.g. 868, 915, 433)");
            return;
        }
        const uint32_t hz = static_cast<uint32_t>(mhz * 1000000.0);
        uint8_t f1 = 0xD7, f2 = 0xDB;
        if (mhz >= 902) { f1 = 0xE1; f2 = 0xE9; }
        else if (mhz < 440) { f1 = 0x6B; f2 = 0x6F; }
        else if (mhz < 510) { f1 = 0x75; f2 = 0x81; }
        else if (mhz < 790) { f1 = 0xC1; f2 = 0xC5; }
        sx::claim(nullptr);
        const uint8_t rc = sx::kStandbyRc;
        sx::command(sx::kCmdSetStandby, &rc, 1);
        sx::setDio3AsTcxoCtrl(sx::kTcxo1_8V, 0x000140);  // 1.8 V TCXO (validated), ~5 ms settle
        sx::clearDeviceErrors();
        sx::setPacketTypeLora();
        sx::setRfFrequency(hz);
        sx::calibrateImage(f1, f2);
        sx::setModulationParamsLora(sx::kLoraSf7, sx::kLoraBw125, sx::kLoraCr45, 0x00);
        sx::setRxen(true);                 // antenna RF switch to RX
        sx::setRx(0xFFFFFF);               // continuous RX
        delay(10);                         // let the PLL lock and RX settle
        int lo = 0, hi = -200;
        long sum = 0;
        const int n = 8;
        for (int i = 0; i < n; ++i) {
            const int r = sx::rssiInstDbm();
            if (i == 0 || r < lo) lo = r;
            if (r > hi) hi = r;
            sum += r;
            delay(20);
        }
        const uint16_t errs = sx::getDeviceErrors();
        const uint8_t st = sx::getStatus();
        sx::setRxen(false);
        sx::release(nullptr);             // this also returns the chip to STDBY_RC
        const int mode = (st >> 4) & 0x07;
        out.printf("  RX at %.3f MHz (SF7/BW125): RSSI min %d / avg %ld / max %d dBm over %d reads\r\n",
                   mhz, lo, sum / n, hi, n);
        out.printf("  status 0x%02X (chip mode %d), device errors 0x%04X\r\n", st, mode, errs);
        if (errs & (1u << 6)) out.println("  -> PLL_LOCK_ERR: the synth did not lock at this frequency");
        else if (mode == 5) out.println("  -> in RX, PLL locked: the receive path and antenna switch are alive");
        else out.printf("  -> chip mode %d (expected 5 = RX): re-check\r\n", mode);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "sniff")) {
        // Capture LoRa packets at a chosen frequency and modem config and print them. This is the
        // bench form of the planned Sniffer tool; it must match the target's SF/BW/sync word to decode.
        const double mhz = (argc >= 3) ? strtod(argv[2], nullptr) : 868.3;
        const int sf = (argc >= 4) ? static_cast<int>(strtol(argv[3], nullptr, 10)) : 7;
        const double bwk = (argc >= 5) ? strtod(argv[4], nullptr) : 125.0;
        uint32_t secs = (argc >= 6) ? static_cast<uint32_t>(strtol(argv[5], nullptr, 10)) : 15;
        if (mhz < 150.0 || mhz > 960.0 || sf < 5 || sf > 12) {
            out.println("  usage: lora sniff [MHz] [SF 5-12] [BW kHz: 62.5|125|250|500] [secs]");
            return;
        }
        if (secs > 20) secs = 20;  // the sniff blocks the C5; keep the link gap short
        uint8_t bw = sx::kLoraBw125;
        if (bwk <= 70) bw = 0x03;        // 62.5 kHz
        else if (bwk <= 180) bw = 0x04;  // 125 kHz
        else if (bwk <= 380) bw = 0x05;  // 250 kHz
        else bw = 0x06;                  // 500 kHz
        const uint8_t ldro = (sf >= 11) ? 1 : 0;
        const uint32_t hz = static_cast<uint32_t>(mhz * 1000000.0);
        uint8_t f1 = 0xD7, f2 = 0xDB;
        if (mhz >= 902) { f1 = 0xE1; f2 = 0xE9; }
        else if (mhz < 440) { f1 = 0x6B; f2 = 0x6F; }
        else if (mhz < 510) { f1 = 0x75; f2 = 0x81; }
        else if (mhz < 790) { f1 = 0xC1; f2 = 0xC5; }
        sx::claim(nullptr);
        const uint8_t rc = sx::kStandbyRc;
        sx::command(sx::kCmdSetStandby, &rc, 1);
        sx::setDio3AsTcxoCtrl(sx::kTcxo1_8V, 0x000140);
        sx::clearDeviceErrors();
        sx::setPacketTypeLora();
        sx::setRfFrequency(hz);
        sx::calibrateImage(f1, f2);
        sx::setModulationParamsLora(static_cast<uint8_t>(sf), bw, sx::kLoraCr45, ldro);
        sx::setPacketParamsLora(8, 1 /*explicit header*/, 255, 1 /*CRC on*/, 0 /*std IQ*/);
        sx::setSyncWordLora(0x12);  // private network (0x34 public/LoRaWAN, 0x2B Meshtastic) - TODO: arg
        sx::setBufferBaseAddress(0, 0);
        sx::setDioIrqParams(sx::kIrqRxDone | sx::kIrqCrcErr | sx::kIrqHeaderErr,
                            sx::kIrqRxDone | sx::kIrqCrcErr | sx::kIrqHeaderErr, 0, 0);
        sx::clearIrqStatus(0xFFFF);
        sx::setRxen(true);
        sx::setRx(0xFFFFFF);
        out.printf("  sniffing %.3f MHz SF%d BW%gk sync 0x12 for %lu s - listening...\r\n", mhz, sf, bwk,
                   static_cast<unsigned long>(secs));
        const uint32_t until = millis() + secs * 1000;
        int got = 0, bad = 0;
        while (static_cast<int32_t>(until - millis()) > 0) {
            const uint16_t irq = sx::getIrqStatus();
            if (irq & (sx::kIrqRxDone | sx::kIrqCrcErr)) {
                uint8_t buf[255];
                const uint8_t n = sx::readRxPacket(buf, sizeof(buf));
                int rssi = 0, snr = 0;
                sx::getPacketStatusLora(rssi, snr);
                const bool crcBad = irq & sx::kIrqCrcErr;
                if (crcBad) ++bad; else ++got;
                out.printf("  [%d dBm, SNR %d] %u B%s:", rssi, snr, n, crcBad ? " CRC-FAIL" : "");
                for (uint8_t i = 0; i < n && i < 32; ++i) out.printf(" %02X", buf[i]);
                out.println(n > 32 ? " ..." : "");
                sx::clearIrqStatus(0xFFFF);
            } else if (irq & sx::kIrqHeaderErr) {
                sx::clearIrqStatus(0xFFFF);
            }
            delay(4);
        }
        sx::setRxen(false);
        sx::command(sx::kCmdSetStandby, &rc, 1);
        sx::release(nullptr);
        out.printf("  done: %d packet(s), %d CRC failures\r\n", got, bad);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "mon")) {  // run the activity monitor locally for a moment
        const double mhz = (argc >= 3) ? strtod(argv[2], nullptr) : 868.3;
        const uint32_t ms = (argc >= 4) ? static_cast<uint32_t>(strtol(argv[3], nullptr, 10)) : 3000;
        loratool::monStart(static_cast<uint32_t>(mhz * 1000000.0));
        const uint32_t until = millis() + (ms > 10000 ? 10000 : ms);
        while (static_cast<int32_t>(until - millis()) > 0) { loratool::poll(); delay(20); }
        out.printf("  %.3f MHz: RSSI now %d, floor %d, peak %d dBm, busy %d%%, packets %lu\r\n",
                   loratool::freqHz() / 1000000.0, loratool::rssiNow(), loratool::rssiFloor(),
                   loratool::rssiPeak(), loratool::busyPct(), static_cast<unsigned long>(loratool::packets()));
        loratool::monStop();
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "pins")) {
        // Shorts between the MCU-driven / bus pins only (NSS IO27 sits next to RXEN IO28 on the header,
        // and the shared SCK/MOSI run alongside). BUSY/DIO1 are module outputs: check those with a meter.
        const int pins[5] = {1, 8, 9, 27, 28};
        const char* nm[5] = {"MISO/IO1", "MOSI/IO8", "SCK/IO9", "NSS/IO27", "RXEN/IO28"};
        int found = 0;
        for (int i = 0; i < 5; ++i)
            for (int j = i + 1; j < 5; ++j)
                if (pinsShorted(pins[i], pins[j]) || pinsShorted(pins[j], pins[i])) {
                    out.printf("  SHORT: %s <-> %s\r\n", nm[i], nm[j]);
                    ++found;
                }
        for (int i = 0; i < 5; ++i) pinMode(pins[i], INPUT);
        out.printf(found ? "  %d short(s) found - fix these before anything else\r\n"
                         : "  no shorts between IO1/8/9/27/28\r\n",
                   found);
        return;
    }
    // Default: one-shot status.
    sx::claim(nullptr);
    const bool ok = sx::present();
    uint8_t rb[2];
    sx::lastReadback(rb);
    const uint8_t st = sx::lastStatus();
    const uint16_t errs = sx::getDeviceErrors();
    const int busy = sx::busyPin();
    sx::release(nullptr);
    out.printf("  SX1262 %s; read-back 0x%02X%02X, status 0x%02X, device errors 0x%04X\r\n",
               ok ? "present" : "not responding", rb[0], rb[1], st, errs);
    if (busy != hal::kNoPin) out.printf("  BUSY (IO%d) now reads %s\r\n", busy, digitalRead(busy) ? "HIGH" : "LOW");
    out.println("  lora [probe [N] | osc [mV] | rssi [MHz] | mon [MHz] [ms] | sniff [MHz] [SF] [BW] | pins]");
}

class LoraTool : public Tool {
public:
    const char* id() const override { return "lora"; }
    const char* title() const override { return "LoRa"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }

    void begin(CommandTable& commands) override {
        loratool::begin();
        if (c5::available())  // on the S3 the radio is on the C5 (proxied over the link): no local probe
            MLOGI("lora", "LoRa radio is on the C5 (driven over the link)");
        else
            MLOGI("lora", loratool::detected() ? "SX1262 present (LoRa ready)" : "no SX1262 on SPI (check wiring)");
        commands.add({"lora", "[probe | osc | rssi | mon | sniff | pins]",
                      "LoRa SX1262: probe the radio, run the activity monitor, sniff packets", cmdLora, this});
    }

    void loop() override { loratool::poll(); }  // service the monitor / sniffer when running
};

}  // namespace

}  // namespace mantis

using mantis::LoraTool;
MANTIS_TOOL(LoraTool)
