// Mantis - tool "lora": Semtech SX1262 long-range radio (Core1262-868M), on the ESP32-C5. See lora.h.
//
// The SX1262 shares the C5's one FSPI bus with the W5500, the nRF24 and the CC1101 (one owner at a time);
// it is driven from the S3 over the link. There is a single receive mode (start/poll/stop): it samples
// the RSSI (energy / channel activity) and, on a fixed spreading factor, decodes the LoRa packets there;
// with the spreading factor set to 0 (Auto) it sweeps the SFs on the frequency to discover a signal.
// The S3 drives it with two screens - Monitor (energy + discovery) and Sniffer (capture + SD save) - over
// the link. Responsible use: licensed/ISM, own mesh + passive detection only - no jamming, flooding or
// spoofing; respect the ~1% 868 duty cycle.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "lora.h"

#include <Arduino.h>

#include <cstdlib>
#include <cstring>
#include <esp_random.h>

#include "core/log.h"
#include "core/tool.h"
#include "drivers/sx1262_radio.h"
#include "hal/hal.h"
#include "mantis_lora_airtime.h"
#include "mantis_lora_scan.h"  // the sweep's listen time per SF, shared with the Scanner on the S3
#include "tools/link/link.h"  // c5::available() - on the S3 the radio is on the C5 (drive it over the link)

namespace mantis {

// ---- LoRa receive mode: energy + packets + SF discovery (public API in lora.h) ----------------
namespace loratool {

namespace {

namespace sx = ::mantis::sx1262radio;

constexpr int kRing = 64;  // RSSI samples kept for the rolling floor/peak and the busy ratio

// The spreading factors the Auto sweep covers on the current frequency.
constexpr uint8_t kScanSfs[] = {7, 8, 9, 10, 11, 12};
constexpr int kScanNSf = static_cast<int>(sizeof(kScanSfs) / sizeof(kScanSfs[0]));

enum class Mode { Off, Run, Band };  // Band: the Waterfall's sweep of the RSSI over a span
Mode g_mode = Mode::Off;
uint32_t g_freqHz = 868300000u;  // a common EU868 channel
uint8_t g_sf = 7;                // 7-12, or 0 = Auto (sweep)
uint8_t g_bw = sx::kLoraBw125;
uint8_t g_sync = 0x12;
uint8_t g_cr = sx::kLoraCr45;    // fixed SF: 1-4 = 4/5..4/8 (the sweep always uses 4/5)
uint8_t g_ldroMode = 0;          // fixed SF: 0 = the Semtech rule, 1 = off, 2 = on
bool g_present = false;

// energy (valid at any SF)
int8_t g_ring[kRing];
int g_ringN = 0, g_ringHead = 0;
int g_rssiNow = 0, g_rssiFloor = 0, g_rssiPeak = -128, g_busyPct = 0;
uint32_t g_lastSampleMs = 0;

// packets (fixed SF)
uint8_t g_pkt[255];
uint8_t g_pktLen = 0;
int g_pktRssi = 0, g_pktSnr = 0;
bool g_pktCrcOk = true;
uint32_t g_pktCount = 0, g_pktSeq = 0;

// SF discovery (Auto): park on g_freqHz and listen at each SF in turn, with the sync word.
//  - A header decodes: a packet of this SF and sync word is coming - wait for its end, it is not cut in
//    half (the sweep used to move on after a fixed dwell, so a 92 ms SF7 packet almost never completed).
//    A good CRC = readable (green); a header or CRC error = in use here (amber).
//  - A preamble and no header within ~24 symbols: another network's packet (another sync word) - or a
//    false trigger, as PreambleDetected also fires at the wrong SF under a strong signal (that lit SF9, 11
//    and 12 while only SF7 was on the air). A channel-activity detection (CAD) at this SF tells which: it
//    correlates LoRa chirps of this SF only, whatever the sync word. Amber only if it confirms.
//  - Activity found at an SF: stay on it for kFocusMs to catch the next packets, then go on.
enum class Step : uint8_t { Listen, WaitHeader, Hold, Cad };
int g_scanSfIdx = 0;          // which SF (index into kScanSfs) we are on now
bool g_scanArmed = false;     // the radio is set up for the current SF
Step g_step = Step::Listen;
uint32_t g_scanStepMs = 0;    // when listening at this SF began
uint32_t g_phaseMs = 0;       // when the current WaitHeader / Hold / Cad phase began
int g_focusIdx = -1;          // the SF the sweep stays on after finding activity there, until g_focusUntil
uint32_t g_focusUntil = 0;
uint32_t g_scanSfSeenMs[kScanNSf];  // millis of the last signal at kScanSfs[i] (a header, or a CAD)
uint32_t g_scanSfDecMs[kScanNSf];   // millis of the last decode with the sync word at kScanSfs[i]
int8_t g_scanSfRssi[kScanNSf];      // RSSI last seen there
uint32_t g_scanSfPreN[kScanNSf];    // since start, per SF (console `lora scan`): preambles heard ...
uint32_t g_scanSfCadN[kScanNSf];    // ... of those, confirmed by a CAD (another network) ...
uint32_t g_scanSfHdrN[kScanNSf];    // ... headers with the sync word ...
uint32_t g_scanSfDecN[kScanNSf];    // ... and packets decoded with a good CRC
uint8_t g_curSf = 0;
bool g_rxOn = false;          // the radio is receiving: RSSI reads are valid only then, not during a CAD

// The Scanner's sweep (start() with sweep 1): a CAD at each SF of lorascan::kHopSf in turn - it catches a
// packet already on the air, preamble or payload, at its SF only. A detection is checked with a second CAD
// at once (a lone CAD hit is sometimes noise; a packet lasts longer than two), then the radio listens at
// that SF with the sync word for kHopFocusMs to decode the next packet, and hops on. After each pass, one
// RSSI reading.
enum class Hop : uint8_t { Arm, Cad, Focus, Hold, Energy };
uint8_t g_sweep = 0;          // Auto: 0 = listen at each SF (the Monitor), 1 = the CAD hop (the Scanner)
Hop g_hop = Hop::Arm;
int g_hopPos = 0;
bool g_hopConfirm = false;    // a CAD found LoRa: a second one at once must too (a lone hit can be noise)
// The hop's CAD threshold, detPeak = SF + 15 (the listen sweep confirms a preamble with SF + 13): the hop runs
// hundreds of CADs a round, and at SF + 13 a quiet channel here gave a few hits a minute on SFs where nothing
// was sent (6 in 40 s; SF + 14: 1; SF + 15: 0), while a real SF8 packet still showed (9 hits, 8 decoded, in
// 40 s of a packet every 2 s). Close to Semtech's table for the SX126x CAD.
constexpr uint8_t kHopPeak = 15;
constexpr uint32_t kHopFocusMs = 3000;

// The Waterfall's band sweep (startBand): the radio steps over the bins, reads the RSSI at each after the
// receiver settles, and keeps the strongest reading per bin; every g_bandRowMs that is a row.
uint32_t g_bandFirst = 0, g_bandStep = 0;
int g_bandN = 0, g_bandIdx = 0;
uint16_t g_bandRowMs = 500;
uint32_t g_bandRowStart = 0;
uint16_t g_bandSweeps = 0, g_bandOutSweeps = 0;
int8_t g_bandMax[kBandMax];  // the row being built
int8_t g_bandOut[kBandMax];  // the last complete row
uint32_t g_bandSeq = 0;
// After each retune the RSSI reads the bottom of the scale until the receiver has its first measure: about
// 133 periods of the bandwidth on the bench (0.4 ms at 500 kHz, 1.1 ms at 125 kHz, 4.3 ms at 31.25 kHz).
// Wait most of that, then read until there is one.
uint32_t g_bandMinWaitUs = 0;
uint32_t g_bandWaitUs = 0, g_bandSteps = 0;  // the mean wait for the RSSI, for the bench

// transmit (Messaging): one packet at a time, then back to receiving
uint16_t g_preamble = 8;      // set by start(): 8 for most networks, 16 for Meshtastic
lora::DutyCycle g_duty;       // airtime spent in the last hour (the sub-band's permille is set per send)
bool g_txBusy = false;        // a send is queued or on the air
bool g_txOnAir = false;       // ... and it is on the air now
// Listen before talk: a queued packet waits a random few slots and goes out when no packet is being
// received at our SF (a preamble or a header heard lately); after kLbtMaxMs it goes out anyway.
uint8_t g_txBuf[255];
uint8_t g_txLen = 0;
int8_t g_txDbm = 0;
uint32_t g_txQueuedMs = 0, g_txDueMs = 0;
uint32_t g_rxBusyUntil = 0;   // a packet is being received until then (millis), as far as we know
constexpr uint32_t kLbtMaxMs = 4000;
uint32_t g_txStartMs = 0, g_txExpectMs = 0;
uint32_t g_txSeq = 0, g_txAirMs = 0, g_txWaitMs = 0;
TxResult g_txResult = TxResult::Sent;
constexpr uint32_t kScanDecayMs = 4000;  // a cell clears if nothing is seen there for this long, so the
                                         // grid shows the current state and stray detections do not linger
constexpr uint32_t kFocusMs = 2000;      // after activity at an SF, stay on it this long
constexpr uint32_t kCadMarginMs = 100;   // a CAD lasts 8 symbols (8 ms at SF7 ... 262 ms at SF12, 125 kHz): wait
                                         // that long and this much more for its end

uint32_t bwHz(uint8_t code) {
    switch (code) {
    case 0x00: return 7810u;
    case 0x08: return 10420u;
    case 0x01: return 15630u;
    case 0x09: return 20830u;
    case 0x02: return 31250u;
    case 0x0A: return 41670u;
    case 0x03: return 62500u;
    case 0x05: return 250000u;
    case 0x06: return 500000u;
    default: return 125000u;
    }
}

// n LoRa symbols at this SF and the bandwidth in use, in ms.
uint32_t symbolsMs(uint8_t sf, uint32_t n) {
    return static_cast<uint32_t>((static_cast<uint64_t>(n) << sf) * 1000u / bwHz(g_bw));
}
// How long the sweep listens at an SF: the same number of symbols at every bandwidth (120 ms at SF7-9 ...
// 520 ms at SF12 at 125 kHz; the Scanner on the S3 times its visits with the same figures).
uint32_t dwellMs(uint8_t sf) { return lorascan::sfListenMs(sf, bwHz(g_bw)); }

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
void endTx(TxResult r) {  // a send is over (or refused): publish its result
    g_txResult = r;
    g_txBusy = false;
    g_txOnAir = false;
    ++g_txSeq;
}

void onYield() {
    g_mode = Mode::Off;
    if (g_txBusy) endTx(TxResult::NotRunning);  // a transmit cut short by another radio taking the bus
}

// Shared RF bring-up to a frequency: take the bus, TCXO on, LoRa packet type, set frequency, image cal.
void setupRf(uint32_t hz) {
    sx::claim(&onYield);  // idempotent if we already hold the bus
    g_present = sx::present();
    sx::setDio3AsTcxoCtrl(sx::kTcxo1_8V, 0x000140);  // 1.8 V TCXO (validated)
    sx::clearDeviceErrors();
    sx::setPacketTypeLora();
    sx::setDio2AsRfSwitchCtrl(true);  // DIO2 raises TXEN during a transmit (bridged on the Core1262)
    sx::setRfFrequency(hz);
    uint8_t f1, f2;
    imageBytes(hz, f1, f2);
    sx::calibrateImage(f1, f2);
}

void resetEnergy() {
    g_ringN = 0;
    g_ringHead = 0;
    g_rssiNow = 0;
    g_rssiFloor = 0;
    g_rssiPeak = -128;
    g_busyPct = 0;
    g_lastSampleMs = 0;
}

void pushEnergy(int r) {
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

void sampleEnergy() {
    if (!g_rxOn) return;  // during a CAD the chip is not receiving: its RSSI is not a reading
    const uint32_t now = millis();
    if (now - g_lastSampleMs < 120) return;  // ~8 samples a second; non-blocking
    g_lastSampleMs = now;
    const int r = sx::rssiInstDbm();
    // Skip invalid / not-yet-settled reads (~-127 dBm, bottom of scale) or they pin the floor low.
    if (r > -125) pushEnergy(r);
}

void stopRadio() {
    if (g_mode == Mode::Off) return;
    sx::setRxen(false);
    const uint8_t rc = sx::kStandbyRc;
    sx::command(sx::kCmdSetStandby, &rc, 1);  // low-power standby
    sx::release(&onYield);                    // free the shared bus
    g_rxOn = false;
    if (g_txBusy) endTx(TxResult::NotRunning);
    g_mode = Mode::Off;
}

// ---- Auto sweep steps (see the state above) ----

void listenAt(uint8_t sf) {  // continuous receive at this SF, with the sync word
    const uint8_t rc = sx::kStandbyRc;
    sx::command(sx::kCmdSetStandby, &rc, 1);
    // The low data rate optimisation by the symbol time (the Semtech rule the meshes follow): SF11 is on at
    // 125 kHz, off at 250 kHz (Meshtastic LongFast) - a mismatch decodes nothing.
    sx::setModulationParamsLora(sf, g_bw, sx::kLoraCr45, lora::ldroRequired(sf, bwHz(g_bw)) ? 1 : 0);
    sx::setPacketParamsLora(8, 1, 255, 1, 0);
    sx::setSyncWordLora(g_sync);
    sx::setDioIrqParams(sx::kIrqPreambleDetected | sx::kIrqHeaderValid | sx::kIrqHeaderErr | sx::kIrqRxDone |
                            sx::kIrqCrcErr,
                        0, 0, 0);
    sx::clearIrqStatus(0xFFFF);
    sx::setRx(0xFFFFFF);
    g_rxOn = true;
}

void cadAt(uint8_t sf) {  // one channel-activity detection at this SF (the modulation is already set)
    g_rxOn = false;
    const uint8_t rc = sx::kStandbyRc;
    sx::command(sx::kCmdSetStandby, &rc, 1);
    sx::setDioIrqParams(sx::kIrqCadDone | sx::kIrqCadDetected, 0, 0, 0);
    // 8 symbols, detPeak SF+13, detMin 10: the settings RadioLib uses, from Semtech AN1200.48 (the hop: SF+15).
    sx::setCadParams(sx::kCadSymbols8, static_cast<uint8_t>(sf + (g_sweep == 1 ? kHopPeak : 13)), 10,
                     sx::kCadExitStandby, 0);
    sx::clearIrqStatus(0xFFFF);
    sx::setCad();
}

void markSeen(int i, uint32_t now, int rssi) {  // LoRa in use at SF i: light the cell, stay on it a while
    g_scanSfSeenMs[i] = now;
    if (rssi < 0) g_scanSfRssi[i] = static_cast<int8_t>(rssi);
    g_focusIdx = i;
    g_focusUntil = now + kFocusMs;
}

void finishPacket(int i, uint16_t irq, uint32_t now) {  // a header with our sync word, then its end
    ++g_scanSfHdrN[i];
    int rssi = 0, snr = 0;
    sx::getPacketStatusLora(rssi, snr);
    if ((irq & sx::kIrqRxDone) && !(irq & sx::kIrqCrcErr)) {
        g_scanSfDecMs[i] = now;
        ++g_scanSfDecN[i];
    }
    markSeen(i, now, rssi);
}

void nextStep(uint32_t now) {  // stay on the focused SF until its time is up, else go to the next SF
    sx::clearIrqStatus(0xFFFF);
    if (!(g_focusIdx == g_scanSfIdx && static_cast<int32_t>(g_focusUntil - now) > 0)) {
        g_focusIdx = -1;
        g_scanSfIdx = (g_scanSfIdx + 1) % kScanNSf;
    }
    g_scanArmed = false;
}

// ---- the Scanner's CAD hop (see the state above) ----

void hopNext(uint32_t now) {
    sx::clearIrqStatus(0xFFFF);
    g_hopConfirm = false;
    if (++g_hopPos < lorascan::kHopN) {
        g_hop = Hop::Arm;
        return;
    }
    g_hopPos = 0;  // a whole pass: receive a moment for one RSSI reading (the energy on the frequency)
    listenAt(kScanSfs[0]);
    g_hop = Hop::Energy;
    g_phaseMs = now;
}

void pollHop(uint32_t now) {
    const uint8_t sf = lorascan::kHopSf[g_hopPos];
    const int i = sf - kScanSfs[0];
    switch (g_hop) {
    case Hop::Arm: {
        const uint8_t rc = sx::kStandbyRc;  // from a receive: the modem is set up in standby
        sx::command(sx::kCmdSetStandby, &rc, 1);
        sx::setModulationParamsLora(sf, g_bw, sx::kLoraCr45, lora::ldroRequired(sf, bwHz(g_bw)) ? 1 : 0);
        cadAt(sf);
        g_curSf = sf;
        g_scanSfIdx = i;
        g_hop = Hop::Cad;
        g_phaseMs = now;
        return;
    }
    case Hop::Cad: {
        const uint16_t irq = sx::getIrqStatus();
        if (!(irq & sx::kIrqCadDone) && now - g_phaseMs < symbolsMs(sf, 8) + kCadMarginMs) return;
        if ((irq & sx::kIrqCadDone) && (irq & sx::kIrqCadDetected)) {
            if (!g_hopConfirm) {  // a packet on the air lasts more than two CADs: ask again before believing it
                g_hopConfirm = true;
                cadAt(sf);
                g_phaseMs = now;
                return;
            }
            g_hopConfirm = false;  // LoRa at this SF, twice: try to read it
            ++g_scanSfCadN[i];
            markSeen(i, now, 0);
            listenAt(sf);
            g_hop = Hop::Focus;
            g_phaseMs = now;
            return;
        }
        hopNext(now);
        return;
    }
    case Hop::Focus: {
        const uint16_t irq = sx::getIrqStatus();
        if (irq & (sx::kIrqRxDone | sx::kIrqCrcErr | sx::kIrqHeaderErr)) {
            finishPacket(i, irq, now);
            hopNext(now);
            return;
        }
        if (irq & sx::kIrqHeaderValid) {  // ours (this SF and sync word): wait for its end
            g_hop = Hop::Hold;
            g_phaseMs = now;
            return;
        }
        if (irq & sx::kIrqPreambleDetected) {
            ++g_scanSfPreN[i];
            sx::clearIrqStatus(sx::kIrqPreambleDetected);
        }
        const uint32_t focus = symbolsMs(sf, 64) > kHopFocusMs ? symbolsMs(sf, 64) : kHopFocusMs;
        if (now - g_phaseMs >= focus) hopNext(now);
        return;
    }
    case Hop::Hold: {
        const uint16_t irq = sx::getIrqStatus();
        if (irq & (sx::kIrqRxDone | sx::kIrqCrcErr | sx::kIrqHeaderErr)) {
            finishPacket(i, irq, now);
            hopNext(now);
        } else if (now - g_phaseMs >= symbolsMs(sf, 300)) {
            finishPacket(i, 0, now);
            hopNext(now);
        }
        return;
    }
    case Hop::Energy:
        if (now - g_phaseMs < 20) return;  // the receive settles
        {
            const int r = sx::rssiInstDbm();
            if (r > -125) pushEnergy(r);
        }
        g_hop = Hop::Arm;
        return;
    }
}

// ---- the Waterfall's band sweep ----

void pollBand() {
    const uint32_t t0 = micros();
    const uint8_t xosc = sx::kStandbyXosc;  // the TCXO stays on between the steps: no 5 ms restart each
    do {
        sx::command(sx::kCmdSetStandby, &xosc, 1);
        sx::setRfFrequency(g_bandFirst + static_cast<uint32_t>(g_bandIdx) * g_bandStep);
        sx::setRx(0xFFFFFF);
        const uint32_t tw = micros();
        delayMicroseconds(g_bandMinWaitUs);
        int r = sx::rssiInstDbm();
        while (r <= -127 && micros() - tw < 10000) {  // no measure yet: read again
            delayMicroseconds(50);
            r = sx::rssiInstDbm();
        }
        g_bandWaitUs += micros() - tw;
        ++g_bandSteps;
        if (r > -128 && r < 0 && r > g_bandMax[g_bandIdx]) g_bandMax[g_bandIdx] = static_cast<int8_t>(r);
        if (++g_bandIdx >= g_bandN) {  // a whole sweep
            g_bandIdx = 0;
            ++g_bandSweeps;
            const uint32_t now = millis();
            if (now - g_bandRowStart >= g_bandRowMs) {  // a row: the strongest reading per bin since the last
                memcpy(g_bandOut, g_bandMax, sizeof(g_bandOut));
                g_bandOutSweeps = g_bandSweeps;
                ++g_bandSeq;
                for (int8_t& v : g_bandMax) v = -128;
                g_bandSweeps = 0;
                g_bandRowStart = now;
            }
        }
    } while (micros() - t0 < 3000);  // a slice of the sweep per call: the loop keeps turning
}

// Low data rate optimisation for the fixed SF: the Semtech rule (symbol >= 16.38 ms), or as start() was
// told - a network that decides it its own way (RNode: symbol > 16 ms in whole milliseconds) must match.
bool ldroOn() { return g_ldroMode == 0 ? lora::ldroRequired(g_sf, bwHz(g_bw)) : g_ldroMode == 2; }

void armFixedRx() {  // the fixed-SF receive: decode packets with the sync word (after start or a transmit)
    sx::setPacketParamsLora(g_preamble, 1 /*explicit header*/, 255, 1 /*CRC on*/, 0 /*std IQ*/);
    sx::setBufferBaseAddress(0, 0);
    // Preamble and header too: they say a packet is arriving, for the listen-before-talk of a send.
    sx::setDioIrqParams(sx::kIrqRxDone | sx::kIrqCrcErr | sx::kIrqHeaderErr | sx::kIrqPreambleDetected |
                            sx::kIrqHeaderValid,
                        sx::kIrqRxDone | sx::kIrqCrcErr | sx::kIrqHeaderErr, 0, 0);
    sx::clearIrqStatus(0xFFFF);
    sx::setRxen(true);
    sx::setRx(0xFFFFFF);
    g_rxOn = true;
}

// A transmit in progress: wait for TxDone (or its time is long over), account the airtime, receive again.
void pollTx() {
    const uint32_t now = millis();
    const uint16_t irq = sx::getIrqStatus();
    const bool done = (irq & sx::kIrqTxDone) != 0;
    if (!done && !(irq & sx::kIrqTimeout) && now - g_txStartMs < g_txExpectMs + 1500u) return;
    g_txAirMs = now - g_txStartMs;
    g_duty.record(g_txStartMs, done ? g_txAirMs : g_txExpectMs);  // a timeout still used the air
    armFixedRx();
    endTx(done ? TxResult::Sent : TxResult::Timeout);
}

uint32_t symbolUs() { return static_cast<uint32_t>((1000000ull << g_sf) / bwHz(g_bw)); }

// A random wait of up to 8 slots of 2.5 symbols before talking, the way the mesh stacks spread their
// transmissions so two nodes that waited for the same packet do not start together.
uint32_t lbtDelayMs() {
    const uint32_t slotMs = symbolUs() * 5 / 2 / 1000 + 1;
    return esp_random() % (8 * slotMs + 1);
}

// Put the queued packet on the air: RX off, TX on (DIO2 drives the switch), TxDone ends it in pollTx().
void startTx() {
    const uint32_t bw = bwHz(g_bw);
    const bool ldro = ldroOn();
    const uint32_t airMs = lora::airtimeUs(g_sf, bw, g_cr, g_preamble, g_txLen, true, true, ldro) / 1000u + 1u;
    g_rxOn = false;
    const uint8_t rc = sx::kStandbyRc;
    sx::command(sx::kCmdSetStandby, &rc, 1);
    sx::setRxen(false);  // the RX side of the RF switch off; DIO2 raises TXEN during the transmit
    sx::setTxPowerDbm(g_txDbm);
    sx::setBufferBaseAddress(0, 0);
    sx::setPacketParamsLora(g_preamble, 1, g_txLen, 1, 0);
    sx::writeTxBuffer(g_txBuf, g_txLen);
    sx::setDioIrqParams(sx::kIrqTxDone | sx::kIrqTimeout, sx::kIrqTxDone | sx::kIrqTimeout, 0, 0);
    sx::clearIrqStatus(0xFFFF);
    g_txExpectMs = airMs;
    // Timeout: the airtime plus a second, in 15.625 us steps (64 per ms).
    sx::setTx((airMs + 1000u) * 64u);
    g_txStartMs = millis();
    g_txOnAir = true;
}

}  // namespace

void begin() {
    if (c5::available()) return;  // on the S3 the radio is on the C5: proxy over the link, no local SPI
    sx::begin();
    g_present = sx::detected();
}

bool detected() { return sx::detected(); }
bool present() { return g_present; }
uint32_t freqHz() { return g_freqHz; }
uint8_t sf() { return g_sf; }
uint8_t bw() { return g_bw; }
uint8_t sync() { return g_sync; }

void start(uint32_t hz, uint8_t sf, uint8_t bw, uint8_t sync, uint8_t preamble, uint8_t cr, uint8_t ldro,
           uint8_t sweep) {
    g_preamble = preamble >= 6 ? preamble : 8;
    g_sweep = sweep == 1 ? 1 : 0;
    g_hop = Hop::Arm;
    g_hopPos = 0;
    g_hopConfirm = false;
    g_cr = (cr >= 1 && cr <= 4) ? cr : sx::kLoraCr45;
    g_ldroMode = ldro <= 2 ? ldro : 0;
    if (hz < 150000000u) hz = 150000000u;
    if (hz > 960000000u) hz = 960000000u;
    if (sf != 0) {
        if (sf < 5) sf = 5;
        if (sf > 12) sf = 12;
    }
    g_freqHz = hz;
    g_sf = sf;
    g_bw = bw;
    g_sync = sync;
    setupRf(hz);
    resetEnergy();
    g_pktLen = 0;
    g_pktRssi = 0;
    g_pktSnr = 0;
    g_pktCrcOk = true;
    g_pktCount = 0;
    g_pktSeq = 0;
    g_scanSfIdx = 0;
    g_scanArmed = false;
    g_step = Step::Listen;
    g_scanStepMs = 0;
    g_phaseMs = 0;
    g_focusIdx = -1;
    g_focusUntil = 0;
    g_curSf = 0;
    g_rxOn = false;
    for (int i = 0; i < kScanNSf; ++i) {
        g_scanSfSeenMs[i] = 0;
        g_scanSfDecMs[i] = 0;
        g_scanSfRssi[i] = 0;
        g_scanSfPreN[i] = 0;
        g_scanSfCadN[i] = 0;
        g_scanSfHdrN[i] = 0;
        g_scanSfDecN[i] = 0;
    }

    g_txBusy = false;
    if (sf != 0) {  // fixed SF: park and decode (energy + packets)
        const uint8_t ldro = ldroOn() ? 1 : 0;
        sx::setModulationParamsLora(sf, bw, g_cr, ldro);
        sx::setSyncWordLora(sync);
        armFixedRx();
    } else {  // Auto: sweep the SFs (the poll arms each one in turn; CAD needs the RX path too)
        sx::setRxen(true);
    }
    g_mode = Mode::Run;
}

void stop() { stopRadio(); }

void poll() {
    if (g_mode == Mode::Band) {
        pollBand();
        return;
    }
    if (g_mode != Mode::Run) return;
    if (g_txOnAir) {  // transmitting: nothing else until it ends
        pollTx();
        return;
    }
    sampleEnergy();  // energy at any SF (RSSI is independent of the modem config)

    if (g_sf != 0) {  // fixed SF: pull packets
        const uint32_t now = millis();
        const uint16_t irq = sx::getIrqStatus();
        if (irq & (sx::kIrqRxDone | sx::kIrqCrcErr)) {
            g_pktLen = sx::readRxPacket(g_pkt, sizeof(g_pkt));
            sx::getPacketStatusLora(g_pktRssi, g_pktSnr);
            g_pktCrcOk = (irq & sx::kIrqCrcErr) == 0;
            ++g_pktCount;
            ++g_pktSeq;
            sx::clearIrqStatus(0xFFFF);
            g_rxBusyUntil = 0;
        } else if (irq & sx::kIrqHeaderErr) {
            sx::clearIrqStatus(0xFFFF);
            g_rxBusyUntil = 0;
        } else if (irq & (sx::kIrqPreambleDetected | sx::kIrqHeaderValid)) {
            // A packet is arriving: busy for a preamble-and-header's time, or a whole packet once its
            // header is valid; RxDone or a header error ends it sooner.
            uint32_t ms = symbolUs() * (g_preamble + 24u) / 1000u + 1u;
            if (irq & sx::kIrqHeaderValid) {
                const uint32_t bw = bwHz(g_bw);
                ms = lora::airtimeUs(g_sf, bw, g_cr, g_preamble, 255, true, true, ldroOn()) /
                     1000u;
            }
            if (static_cast<int32_t>(now + ms - g_rxBusyUntil) > 0) g_rxBusyUntil = now + ms;
            sx::clearIrqStatus(sx::kIrqPreambleDetected | sx::kIrqHeaderValid);
        }
        if (g_txBusy && static_cast<int32_t>(now - g_txDueMs) >= 0) {  // a queued send is due
            if (static_cast<int32_t>(g_rxBusyUntil - now) > 0 && now - g_txQueuedMs < kLbtMaxMs)
                g_txDueMs = g_rxBusyUntil + lbtDelayMs();  // someone is talking: wait for the end, then a few slots
            else
                startTx();
        }
        return;
    }

    const uint32_t now = millis();
    if (g_sweep == 1) {  // the Scanner's CAD hop
        pollHop(now);
        return;
    }
    // Auto: listen at each SF in turn (see the state above).
    const int i = g_scanSfIdx;
    const uint8_t sf = kScanSfs[i];
    if (!g_scanArmed) {
        listenAt(sf);
        g_curSf = sf;
        g_step = Step::Listen;
        g_scanStepMs = now;
        g_scanArmed = true;
        return;
    }
    switch (g_step) {
    case Step::Listen:
    case Step::WaitHeader: {
        const uint16_t irq = sx::getIrqStatus();
        if (irq & (sx::kIrqRxDone | sx::kIrqCrcErr | sx::kIrqHeaderErr)) {  // a packet ended
            finishPacket(i, irq, now);
            nextStep(now);
            return;
        }
        if (irq & sx::kIrqHeaderValid) {  // ours (this SF and sync word): wait for its end, do not cut it
            g_step = Step::Hold;
            g_phaseMs = now;
            return;
        }
        if (g_step == Step::Listen) {
            if (irq & sx::kIrqPreambleDetected) {
                ++g_scanSfPreN[i];
                g_step = Step::WaitHeader;
                g_phaseMs = now;
                return;
            }
            const bool focused = g_focusIdx == i && static_cast<int32_t>(g_focusUntil - now) > 0;
            if (!focused && now - g_scanStepMs >= dwellMs(sf)) nextStep(now);
            return;
        }
        // WaitHeader: our header comes within ~20 symbols of the preamble. None: another network or a
        // false trigger - a CAD at this SF tells which.
        if (now - g_phaseMs >= symbolsMs(sf, 24)) {
            cadAt(sf);
            g_step = Step::Cad;
            g_phaseMs = now;
        }
        return;
    }
    case Step::Hold: {
        const uint16_t irq = sx::getIrqStatus();
        if (irq & (sx::kIrqRxDone | sx::kIrqCrcErr | sx::kIrqHeaderErr)) {
            finishPacket(i, irq, now);
            nextStep(now);
        } else if (now - g_phaseMs >= symbolsMs(sf, 300)) {  // longer than a 255-byte packet: give up on it
            finishPacket(i, 0, now);                          // (the header was ours: the SF is in use)
            nextStep(now);
        }
        return;
    }
    case Step::Cad: {
        const uint16_t irq = sx::getIrqStatus();
        if (!(irq & sx::kIrqCadDone) && now - g_phaseMs < symbolsMs(sf, 8) + kCadMarginMs) return;
        if ((irq & sx::kIrqCadDone) && (irq & sx::kIrqCadDetected)) {  // LoRa chirps at this SF: in use
            ++g_scanSfCadN[i];
            markSeen(i, now, 0);
        }
        nextStep(now);
        return;
    }
    }
}

bool running() { return g_mode != Mode::Off; }

void startBand(uint32_t firstHz, uint32_t stepHz, uint8_t n, uint8_t bw, uint16_t rowMs) {
    if (n == 0) n = 1;
    if (n > kBandMax) n = kBandMax;
    const uint32_t mid = firstHz + stepHz * (n - 1u) / 2u;
    g_freqHz = firstHz;
    g_sf = 0;
    g_bw = bw;
    setupRf(mid);  // the bus, the TCXO, LoRa, and the image calibration for the span's band
    resetEnergy();
    g_txBusy = false;
    sx::setModulationParamsLora(7, bw, sx::kLoraCr45, 0);  // the receiver's bandwidth: one bin's width
    sx::setPacketParamsLora(8, 1, 255, 1, 0);
    sx::setDioIrqParams(0, 0, 0, 0);
    sx::clearIrqStatus(0xFFFF);
    sx::setRxen(true);
    g_rxOn = false;
    g_bandFirst = firstHz;
    g_bandStep = stepHz;
    g_bandN = n;
    g_bandIdx = 0;
    g_bandRowMs = rowMs >= 100 ? rowMs : 100;
    g_bandRowStart = millis();
    g_bandSweeps = g_bandOutSweeps = 0;
    g_bandMinWaitUs = 100000000u / bwHz(bw);  // 100 periods of the bandwidth, in us
    g_bandWaitUs = g_bandSteps = 0;
    for (int8_t& v : g_bandMax) v = -128;
    for (int8_t& v : g_bandOut) v = -128;
    g_mode = Mode::Band;
}
bool banding() { return g_mode == Mode::Band; }
uint32_t bandSeq() { return g_bandSeq; }
const int8_t* bandRow() { return g_bandOut; }
uint8_t bandBins() { return static_cast<uint8_t>(g_bandN); }
uint16_t bandSweeps() { return g_bandOutSweeps; }
uint32_t bandWaitUs() { return g_bandSteps ? g_bandWaitUs / g_bandSteps : 0; }

TxResult send(const uint8_t* data, uint8_t len, int8_t dbm) {
    if (g_txBusy) return TxResult::Busy;
    if (g_mode != Mode::Run || g_sf == 0) {
        endTx(TxResult::NotRunning);
        return TxResult::NotRunning;
    }
    if (data == nullptr || len == 0) {
        endTx(TxResult::TooLong);
        return TxResult::TooLong;
    }
    const uint32_t bw = bwHz(g_bw);
    const bool ldro = ldroOn();
    const uint32_t airMs = lora::airtimeUs(g_sf, bw, g_cr, g_preamble, len, true, true, ldro) / 1000u + 1u;
    g_duty.setPermille(lora::dutyPermilleFor(g_freqHz));
    const uint32_t now = millis();
    if (!g_duty.canSend(now, airMs, &g_txWaitMs)) {
        endTx(TxResult::DutyCycle);
        return TxResult::DutyCycle;
    }
    const int8_t cap = lora::maxPowerDbmFor(g_freqHz);
    if (dbm > cap) dbm = cap;
    if (dbm > 22) dbm = 22;  // the SX1262's own maximum
    // Queue it: poll() puts it on the air after a random few slots, once no packet is being received.
    memcpy(g_txBuf, data, len);
    g_txLen = len;
    g_txDbm = dbm;
    g_txQueuedMs = now;
    g_txDueMs = now + lbtDelayMs();
    g_txWaitMs = 0;
    g_txOnAir = false;
    g_txBusy = true;
    return TxResult::Sent;
}

bool txBusy() { return g_txBusy; }
uint32_t txSeq() { return g_txSeq; }
TxResult txResult() { return g_txResult; }
uint32_t txAirMs() { return g_txAirMs; }
uint32_t txWaitMs() { return g_txWaitMs; }
uint32_t dutyUsedMs() {
    g_duty.setPermille(lora::dutyPermilleFor(g_freqHz));
    return g_duty.usedMs(millis());
}
uint32_t dutyBudgetMs() {
    g_duty.setPermille(lora::dutyPermilleFor(g_freqHz));
    return g_duty.budgetMs();
}
const char* txResultText(TxResult r) {
    switch (r) {
    case TxResult::Sent: return "sent";
    case TxResult::Busy: return "busy (a send is in progress)";
    case TxResult::DutyCycle: return "duty cycle: no airtime left";
    case TxResult::NotRunning: return "the radio is not receiving on a fixed SF";
    case TxResult::TooLong: return "empty or too long";
    case TxResult::Timeout: return "no TxDone (timeout)";
    }
    return "?";
}
int rssiNow() { return g_rssiNow; }
int rssiFloor() { return g_rssiFloor; }
int rssiPeak() { return g_rssiPeak; }
int busyPct() { return g_busyPct; }

uint32_t pktCount() { return g_pktCount; }
uint32_t pktSeq() { return g_pktSeq; }
const uint8_t* pkt() { return g_pkt; }
uint8_t pktLen() { return g_pktLen; }
int pktRssi() { return g_pktRssi; }
int pktSnr() { return g_pktSnr; }
bool pktCrcOk() { return g_pktCrcOk; }

int scanSfCount() { return kScanNSf; }
uint8_t scanSfAt(int i) { return (i >= 0 && i < kScanNSf) ? kScanSfs[i] : 0; }
uint8_t scanCurSf() { return g_curSf; }
uint16_t scanSeenMask() {
    uint16_t m = 0;
    const uint32_t now = millis();
    for (int i = 0; i < kScanNSf; ++i)
        if (g_scanSfSeenMs[i] != 0 && now - g_scanSfSeenMs[i] < kScanDecayMs) m |= static_cast<uint16_t>(1u << i);
    return m;
}
uint16_t scanDecodedMask() {
    uint16_t m = 0;
    const uint32_t now = millis();
    for (int i = 0; i < kScanNSf; ++i)
        if (g_scanSfDecMs[i] != 0 && now - g_scanSfDecMs[i] < kScanDecayMs) m |= static_cast<uint16_t>(1u << i);
    return m;
}
int8_t scanSfRssi(int i) { return (i >= 0 && i < kScanNSf) ? g_scanSfRssi[i] : 0; }
uint32_t scanSfPreambles(int i) { return (i >= 0 && i < kScanNSf) ? g_scanSfPreN[i] : 0; }
uint32_t scanSfCadHits(int i) { return (i >= 0 && i < kScanNSf) ? g_scanSfCadN[i] : 0; }
uint32_t scanSfHeaders(int i) { return (i >= 0 && i < kScanNSf) ? g_scanSfHdrN[i] : 0; }
uint32_t scanSfDecodes(int i) { return (i >= 0 && i < kScanNSf) ? g_scanSfDecN[i] : 0; }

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
        // Passive RX at a LoRa frequency and read the instantaneous RSSI - the HW test of the PLL lock
        // and the antenna RF switch (RXEN). No transmit.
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
        // Capture LoRa packets at a chosen frequency and modem config and print them. This is the bench
        // form of the Sniffer screen; it must match the target's SF/BW/sync word to decode.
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
        sx::setSyncWordLora(0x12);  // private network (0x34 public/LoRaWAN, 0x2B Meshtastic)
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
    if (argc >= 2 && equalsIgnoreCase(argv[1], "rx")) {  // run the receive mode locally for a moment
        const double mhz = (argc >= 3) ? strtod(argv[2], nullptr) : 868.3;
        const int sf = (argc >= 4) ? static_cast<int>(strtol(argv[3], nullptr, 10)) : 7;
        loratool::start(static_cast<uint32_t>(mhz * 1000000.0), static_cast<uint8_t>(sf), sx::kLoraBw125, 0x12);
        const uint32_t until = millis() + 5000;
        while (static_cast<int32_t>(until - millis()) > 0) { loratool::poll(); delay(10); }
        out.printf("  %.3f MHz SF%d: RSSI now %d, floor %d, peak %d dBm, busy %d%%, packets %lu\r\n",
                   loratool::freqHz() / 1000000.0, sf, loratool::rssiNow(), loratool::rssiFloor(),
                   loratool::rssiPeak(), loratool::busyPct(),
                   static_cast<unsigned long>(loratool::pktCount()));
        loratool::stop();
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "status")) {  // what the receive is doing now (e.g. for the S3)
        out.printf("  %s, %.3f MHz SF%u sync 0x%02X; RSSI %d (floor %d); packets %lu; sends %lu (last: %s, %lu ms); "
                   "airtime %lu of %lu ms in the last hour\r\n",
                   loratool::running() ? "receiving" : "stopped", loratool::freqHz() / 1000000.0, loratool::sf(),
                   loratool::sync(), loratool::rssiNow(), loratool::rssiFloor(),
                   static_cast<unsigned long>(loratool::pktCount()), static_cast<unsigned long>(loratool::txSeq()),
                   loratool::txResultText(loratool::txResult()), static_cast<unsigned long>(loratool::txAirMs()),
                   static_cast<unsigned long>(loratool::dutyUsedMs()), static_cast<unsigned long>(loratool::dutyBudgetMs()));
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "tx")) {
        // Send one packet (own devices only): lora tx <MHz> <SF> <text...> [at 14 dBm, sync 0x12, BW125].
        // Starts the receive on that config if it is not running there, sends, waits for the end.
        if (argc < 5) {
            out.println("usage: lora tx <MHz> <SF 7-12> <text...>");
            return;
        }
        const uint32_t hz = static_cast<uint32_t>(strtod(argv[2], nullptr) * 1000000.0);
        const uint8_t sf = static_cast<uint8_t>(strtol(argv[3], nullptr, 10));
        char text[200];
        size_t k = 0;
        for (int i = 4; i < argc && k < sizeof(text) - 1; ++i) {
            if (i > 4 && k < sizeof(text) - 1) text[k++] = ' ';
            for (const char* c = argv[i]; *c && k < sizeof(text) - 1; ++c) text[k++] = *c;
        }
        text[k] = '\0';
        const bool wasRunning = loratool::running();
        if (!wasRunning || loratool::freqHz() != hz || loratool::sf() != sf)
            loratool::start(hz, sf, sx::kLoraBw125, 0x12);
        const uint32_t seq = loratool::txSeq();
        const loratool::TxResult r = loratool::send(reinterpret_cast<const uint8_t*>(text), static_cast<uint8_t>(k), 14);
        if (r == loratool::TxResult::Sent) {
            const uint32_t until = millis() + 5000;
            while (loratool::txSeq() == seq && static_cast<int32_t>(until - millis()) > 0) {
                loratool::poll();
                delay(2);
            }
        }
        const loratool::TxResult end = loratool::txSeq() != seq ? loratool::txResult() : r;
        out.printf("  %u bytes at %.3f MHz SF%u: %s", static_cast<unsigned>(k), hz / 1000000.0, sf,
                   loratool::txResultText(end));
        if (end == loratool::TxResult::Sent) out.printf(", airtime %lu ms", static_cast<unsigned long>(loratool::txAirMs()));
        if (end == loratool::TxResult::DutyCycle)
            out.printf(", wait %lu s", static_cast<unsigned long>(loratool::txWaitMs() / 1000));
        out.printf("; duty %lu of %lu ms used in the last hour\r\n", static_cast<unsigned long>(loratool::dutyUsedMs()),
                   static_cast<unsigned long>(loratool::dutyBudgetMs()));
        out.printf("  device errors 0x%04X\r\n", sx::getDeviceErrors());
        if (!wasRunning) loratool::stop();
        return;
    }
    if (argc >= 2 && (equalsIgnoreCase(argv[1], "scan") || equalsIgnoreCase(argv[1], "hop"))) {
        const bool hop = equalsIgnoreCase(argv[1], "hop");  // the Scanner's CAD hop instead of the listen sweep
        // Run the Monitor's SF sweep on a frequency and report, per SF, what it found over the whole run:
        // preambles heard, of those confirmed by a channel-activity detection (LoRa at this SF, another
        // network), headers and whole packets decoded with the sync word (0x12 unless given). A preamble that
        // the CAD does not confirm was a false trigger (a strong signal at another SF). Finds an SF without its
        // network code. lora scan [MHz] [secs] [BW kHz] [sync hex]; lora hop takes the same arguments and
        // runs the Scanner's CAD hop instead (a CAD at each SF in turn, then a listen where it finds LoRa).
        const double mhz = (argc >= 3) ? strtod(argv[2], nullptr) : 868.3;
        uint32_t secs = (argc >= 4) ? static_cast<uint32_t>(strtol(argv[3], nullptr, 10)) : 20;
        if (secs > 40) secs = 40;
        const double bwk = (argc >= 5) ? strtod(argv[4], nullptr) : 125.0;
        const uint8_t sync = (argc >= 6) ? static_cast<uint8_t>(strtol(argv[5], nullptr, 16)) : 0x12;
        const uint8_t bw = lorascan::bwCode(static_cast<uint32_t>(bwk * 1000.0 + 0.5));
        loratool::start(static_cast<uint32_t>(mhz * 1000000.0), 0 /*Auto*/, bw, sync, 8, 1, 0, hop ? 1 : 0);
        out.printf("  %s %.3f MHz, %g kHz for %lu s (decode tries sync 0x%02X)...\r\n",
                   hop ? "CAD hop on" : "scanning (listen per SF, CAD checks)", mhz, bwk,
                   static_cast<unsigned long>(secs), sync);
        const uint32_t until = millis() + secs * 1000;
        while (static_cast<int32_t>(until - millis()) > 0) { loratool::poll(); delay(2); }
        int found = 0;
        for (int i = 0; i < loratool::scanSfCount(); ++i) {
            const uint32_t pre = loratool::scanSfPreambles(i), cad = loratool::scanSfCadHits(i),
                           hdr = loratool::scanSfHeaders(i), dec = loratool::scanSfDecodes(i);
            const char* verdict = dec ? "DECODED (with the sync word)" : (hdr || cad) ? "signal (unknown code)" : "-";
            out.printf("  SF%-2u: preamble %3lu  CAD %3lu  header %3lu  decoded %3lu   %s\r\n",
                       loratool::scanSfAt(i), static_cast<unsigned long>(pre), static_cast<unsigned long>(cad),
                       static_cast<unsigned long>(hdr), static_cast<unsigned long>(dec), verdict);
            if (dec || hdr || cad) ++found;
        }
        loratool::stop();
        out.printf("  %d SF(s) with a signal at %.3f MHz\r\n", found, mhz);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "band")) {
        // The Waterfall's sweep on the bench: lora band [startMHz] [endMHz] [bins] [secs]. Prints the sweep
        // rate, the wait for the RSSI after each retune, the floor and the strongest bins.
        const double a = (argc >= 3) ? strtod(argv[2], nullptr) : 863.0;
        const double b = (argc >= 4) ? strtod(argv[3], nullptr) : 870.0;
        int n = (argc >= 5) ? static_cast<int>(strtol(argv[4], nullptr, 10)) : loratool::kBandMax;
        uint32_t secs = (argc >= 6) ? static_cast<uint32_t>(strtol(argv[5], nullptr, 10)) : 5;
        if (n < 8) n = 8;
        if (n > loratool::kBandMax) n = loratool::kBandMax;
        if (secs > 20) secs = 20;
        if (b <= a || a < 150.0 || b > 960.0) {
            out.println("  usage: lora band [startMHz] [endMHz] [bins] [secs]");
            return;
        }
        const uint32_t span = static_cast<uint32_t>((b - a) * 1e6);
        const uint32_t step = span / static_cast<uint32_t>(n);
        const uint32_t first = static_cast<uint32_t>(a * 1e6) + step / 2;
        const uint8_t bw = lorascan::bwCode(step);
        loratool::startBand(first, step, static_cast<uint8_t>(n), bw, 500);
        int8_t hold[loratool::kBandMax];
        for (int8_t& v : hold) v = -128;
        uint32_t rows = 0, sweeps = 0, seq = loratool::bandSeq(), unset = 0, reads = 0;
        const uint32_t t0 = millis();
        while (millis() - t0 < secs * 1000) {
            loratool::poll();
            if (loratool::bandSeq() != seq) {
                seq = loratool::bandSeq();
                ++rows;
                sweeps += loratool::bandSweeps();
                const int8_t* r = loratool::bandRow();
                for (int i = 0; i < n; ++i) {
                    ++reads;
                    if (r[i] <= -127) ++unset;
                    if (r[i] > hold[i]) hold[i] = r[i];
                }
            }
            delay(1);
        }
        const uint32_t waitUs = loratool::bandWaitUs();
        loratool::stop();
        int8_t sorted[loratool::kBandMax];
        memcpy(sorted, hold, static_cast<size_t>(n));
        for (int i = 1; i < n; ++i)
            for (int j = i; j > 0 && sorted[j - 1] > sorted[j]; --j) {
                const int8_t t = sorted[j];
                sorted[j] = sorted[j - 1];
                sorted[j - 1] = t;
            }
        out.printf("  %.3f-%.3f MHz, %d bins of %lu Hz (BW code 0x%02X): %lu rows, %lu sweeps in %lu s = "
                   "%lu ms a sweep\r\n",
                   a, b, n, static_cast<unsigned long>(step), bw, static_cast<unsigned long>(rows),
                   static_cast<unsigned long>(sweeps), static_cast<unsigned long>(secs),
                   static_cast<unsigned long>(sweeps ? secs * 1000 / sweeps : 0));
        out.printf("  the RSSI came %lu us after each retune\r\n", static_cast<unsigned long>(waitUs));
        out.printf("  max hold: min %d, 25%% %d, median %d, max %d dBm; bins at the bottom of the scale %lu of "
                   "%lu\r\n",
                   sorted[0], sorted[n / 4], sorted[n / 2], sorted[n - 1], static_cast<unsigned long>(unset),
                   static_cast<unsigned long>(reads));
        for (int k = 0; k < 5; ++k) {  // the strongest bins
            int best = 0;
            for (int i = 1; i < n; ++i)
                if (hold[i] > hold[best]) best = i;
            out.printf("   %.4f MHz  %d dBm\r\n", (first + static_cast<uint32_t>(best) * step) / 1e6, hold[best]);
            hold[best] = -128;
        }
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
    out.println("  lora [probe | osc | rssi | rx | sniff | scan | hop | band | pins]");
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
        commands.add({"lora", "[probe | osc | rssi | rx | sniff | scan | hop | band | tx | status | pins]",
                      "LoRa SX1262: probe, receive (energy+packets), sniff, scan SFs, send a test packet",
                      cmdLora, this});
    }

    void loop() override { loratool::poll(); }  // service the receive mode when running
};

}  // namespace

}  // namespace mantis

using mantis::LoraTool;
MANTIS_TOOL(LoraTool)
