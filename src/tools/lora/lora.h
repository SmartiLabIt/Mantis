// Mantis - tool "lora": Semtech SX1262 long-range radio (Core1262-868M), on the ESP32-C5.
//
// This is the local implementation that runs on the C5 (where the radio is) and is driven from its
// console; the S3 drives it over the link with one screen (the LoRa "Analyzer"). There is a single
// receive mode that does everything at once: it samples the RSSI of the chosen frequency (energy /
// activity), and - on a fixed spreading factor - decodes the LoRa packets there (sniffer). With the
// spreading factor set to 0 (Auto) it instead sweeps the SFs on that frequency and reports where a
// signal is present (preamble detect, independent of the sync word) and whether it decodes - the way
// to find an unknown signal's SF. Responsible use: licensed/ISM use, own mesh and passive detection
// only - no jamming, flooding or spoofing; respect the 868 duty cycle.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::loratool {

void begin();
bool detected();  // the SX1262 answered the startup self-probe
bool present();   // the SX1262 answered on SPI at the last start

// The radio runs one receive mode at a time (it is one SPI owner). start() takes the shared bus and
// brings the radio up on (hz, spreading factor, SX126x bandwidth code, sync word); calling it again
// retunes in place. A spreading factor of 0 means Auto: sweep the SFs on this frequency to discover a
// signal (no packet decode). stop() frees the bus. poll() services the mode and must be called often
// (non-blocking, self-throttled). running() is the state, including when the bus arbiter stopped it.
// preamble: the LoRa preamble length in symbols, for the fixed-SF receive and for sending (8 for most
// networks; Meshtastic uses 16). cr: the coding rate, 1-4 = 4/5..4/8. ldro: the low data rate
// optimisation, 0 = the Semtech rule (on when a symbol lasts 16.38 ms or more), 1 = off, 2 = on - for a
// network that decides it another way (an RNode turns it on only above 16 ms in whole milliseconds).
// sweep, with sf 0: 0 = listen at each SF in turn for a preamble (the Monitor), 1 = hop a channel-activity
// detection over the SFs and listen where it finds LoRa (the Scanner: it also catches a packet already on
// the air, by its payload).
void start(uint32_t hz, uint8_t sf, uint8_t bw, uint8_t sync, uint8_t preamble = 8, uint8_t cr = 1,
           uint8_t ldro = 0, uint8_t sweep = 0);
void stop();
void poll();
bool running();

// The Waterfall's band sweep: step over n bins (up to kBandMax) from firstHz, stepHz apart, the receiver at
// the SX126x bandwidth code bw, reading the RSSI at each; every rowMs the strongest reading per bin over the
// sweeps of that time is a row: bandSeq() counts them, bandRow() is the last (dBm, -128 = no reading),
// bandSweeps() how many sweeps it took. stop() ends it like the receive.
constexpr int kBandMax = 224;
void startBand(uint32_t firstHz, uint32_t stepHz, uint8_t n, uint8_t bw, uint16_t rowMs);
bool banding();
uint32_t bandSeq();
const int8_t* bandRow();
uint8_t bandBins();
uint16_t bandSweeps();
uint32_t bandWaitUs();  // the mean wait for the RSSI after a retune since startBand(), us

uint32_t freqHz();   // the frequency being received
uint8_t sf();        // the spreading factor, 7-12, or 0 = Auto (sweeping)
uint8_t bw();        // the SX126x LoRa bandwidth code
uint8_t sync();      // the LoRa sync word used to decode

// Energy readings (valid while running(), at any SF including Auto). RSSI is RF power, independent of
// the modem config, so these show channel activity even when nothing decodes.
int rssiNow();       // current instantaneous RSSI, dBm
int rssiFloor();     // rolling minimum (noise floor), dBm
int rssiPeak();      // rolling maximum (peak activity), dBm
int busyPct();       // share of recent samples above the floor, 0-100 (channel activity)

// Packet readings (valid on a fixed SF). seq() increments on each captured packet, so the link can
// stream a new one when it changes; pkt()/pktLen() are the last payload.
uint32_t pktCount();  // total packets captured since the last start
uint32_t pktSeq();    // increments on each new packet
const uint8_t* pkt();
uint8_t pktLen();
int pktRssi();
int pktSnr();
bool pktCrcOk();

// Scan readings (valid while sf() == 0 / Auto). The sweep covers a fixed set of SFs on the current
// frequency; curSf() is the SF being visited right now. seenMask()/decodedMask() have bit i set for the
// i-th SF in the set (SF 7 + i), for a few seconds after it happened: "seen" = LoRa is in use there (a
// header with the sync word, or a preamble confirmed by a channel-activity detection); "decoded" = a
// whole packet decoded with the sync word and a good CRC. sfCount() is the set size; sfAt(i) its SF;
// sfRssi(i) the RSSI last seen there (0 = never). The counts since start() are for the console: preambles
// heard, of those confirmed by a CAD (another network), headers with the sync word, packets decoded.
// Transmit (own devices only, duty-cycle aware), for the Messaging tool. send() sends one LoRa packet on
// the receive's frequency, spreading factor, bandwidth and sync word - the radio must be running on a
// fixed SF - then goes back to receiving. It first checks the ETSI duty cycle of that sub-band over the
// last hour (1 % on most of 868 MHz, 10 % on 869.4-869.65) and caps the power at the band's limit. Non-
// blocking: poll() finishes it. txSeq() increments when a send ends (sent, refused or failed); txResult(),
// txAirMs() and txWaitMs() describe the last one. dutyUsedMs()/dutyBudgetMs(): the airtime spent in the
// last hour on the current sub-band, and what it allows.
enum class TxResult : uint8_t { Sent = 0, Busy = 1, DutyCycle = 2, NotRunning = 3, TooLong = 4, Timeout = 5 };
TxResult send(const uint8_t* data, uint8_t len, int8_t dbm);  // Sent = started (the end comes via txSeq)
bool txBusy();
uint32_t txSeq();
TxResult txResult();
uint32_t txAirMs();     // the measured airtime of the last packet sent, ms
uint32_t txWaitMs();    // after a DutyCycle refusal: how long until it would fit, ms
uint32_t dutyUsedMs();
uint32_t dutyBudgetMs();
const char* txResultText(TxResult r);

int scanSfCount();
uint8_t scanSfAt(int i);
uint8_t scanCurSf();
uint16_t scanSeenMask();
uint16_t scanDecodedMask();
int8_t scanSfRssi(int i);
uint32_t scanSfPreambles(int i);
uint32_t scanSfCadHits(int i);
uint32_t scanSfHeaders(int i);
uint32_t scanSfDecodes(int i);

}  // namespace mantis::loratool
