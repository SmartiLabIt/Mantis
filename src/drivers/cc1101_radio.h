// Mantis - low-level CC1101 sub-GHz SPI access, for the subghz tool (record and replay YOUR OWN remote).
//
// Just the register, strobe and status access over SPI, plus the one-owner arbiter the C5 uses to share
// its single SPI host between the W5500, the nRF24 and the CC1101 (one radio at a time). The tool builds
// its modes (OOK async RX/TX, RSSI activity) on top of these primitives. Pins come from the board
// profile; begin() returns false when the board has no CC1101 pins. The async OOK data line is GDO0: in
// RX the CC1101 drives it with the demodulated signal, in TX the MCU drives it - so only GDO0 is wired.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::cc1101radio {

// Configuration registers (the subset the tool sets).
constexpr uint8_t kIOCFG2   = 0x00;
constexpr uint8_t kIOCFG0   = 0x02;
constexpr uint8_t kFIFOTHR  = 0x03;
constexpr uint8_t kPKTLEN   = 0x06;
constexpr uint8_t kPKTCTRL1 = 0x07;
constexpr uint8_t kPKTCTRL0 = 0x08;
constexpr uint8_t kFREQ2    = 0x0D;
constexpr uint8_t kFREQ1    = 0x0E;
constexpr uint8_t kFREQ0    = 0x0F;
constexpr uint8_t kMDMCFG4  = 0x10;
constexpr uint8_t kMDMCFG3  = 0x11;
constexpr uint8_t kMDMCFG2  = 0x12;
constexpr uint8_t kMDMCFG1  = 0x13;
constexpr uint8_t kMDMCFG0  = 0x14;
constexpr uint8_t kMCSM0    = 0x18;
constexpr uint8_t kFOCCFG   = 0x19;
constexpr uint8_t kAGCCTRL2 = 0x1B;
constexpr uint8_t kAGCCTRL1 = 0x1C;
constexpr uint8_t kAGCCTRL0 = 0x1D;
constexpr uint8_t kFREND1   = 0x21;
constexpr uint8_t kFREND0   = 0x22;
constexpr uint8_t kFSCAL3   = 0x23;
constexpr uint8_t kFSCAL2   = 0x24;
constexpr uint8_t kFSCAL1   = 0x25;
constexpr uint8_t kFSCAL0   = 0x26;
constexpr uint8_t kTEST2    = 0x2C;
constexpr uint8_t kTEST1    = 0x2D;
constexpr uint8_t kTEST0    = 0x2E;

// Status registers: read with the burst bit set (0xC0 | addr), because 0x30-0x3D without it are strobes.
constexpr uint8_t kPARTNUM   = 0x30;
constexpr uint8_t kVERSION   = 0x31;
constexpr uint8_t kRSSI      = 0x34;
constexpr uint8_t kMARCSTATE = 0x35;

// Command strobes.
constexpr uint8_t kSRES  = 0x30;  // reset
constexpr uint8_t kSCAL  = 0x33;  // calibrate frequency synth
constexpr uint8_t kSRX   = 0x34;  // enter RX
constexpr uint8_t kSTX   = 0x35;  // enter TX
constexpr uint8_t kSIDLE = 0x36;  // exit RX/TX to IDLE
constexpr uint8_t kSFRX  = 0x3A;  // flush RX FIFO
constexpr uint8_t kSFTX  = 0x3B;  // flush TX FIFO

constexpr uint8_t kPatable = 0x3E;

bool begin();      // sets up the pins from the board profile; false if no CC1101 pins
bool available();  // begin() set the pins up
bool present();    // a VERSION read-back is a sane (non-floating) value
uint8_t version(); // the last VERSION byte read (0 until present() runs)
bool detected();   // the result of the last probe (at start, or probe()), no bus needed
bool holding();    // the CC1101 holds the shared SPI host right now
// A fresh VERSION read for the Diagnostics screen: takes the shared bus, reads, hands it back. Call it
// only when no driver holds the bus (taking it stops the others); while the CC1101 holds it, the last
// result.
bool probe();

void reset();  // datasheet power-on reset (CSN toggle + SRES, wait for the chip to be ready)

uint8_t readReg(uint8_t addr);     // configuration register (0x00-0x2E)
uint8_t readStatus(uint8_t addr);  // status register (0x30-0x3D), burst bit set
void writeReg(uint8_t addr, uint8_t value);
void writeBurst(uint8_t addr, const uint8_t* data, size_t len);
uint8_t strobe(uint8_t cmd);  // returns the chip status byte
int rssiDbm();                // decode the RSSI status register to dBm

int gdo0Pin();  // the async OOK data line (board profile GDO0): the tool captures / drives TX on it

// One-owner arbiter (like the nRF24): claim() stops the previous owner, brings the wired Ethernet down
// and stops the nRF24 if either held the shared SPI host, then takes it; release() hands it back.
using StopFn = void (*)();
void claim(StopFn stop);
void release(StopFn stop);

// Give the shared SPI host up for another driver (the W5500 or the nRF24): stop the active CC1101 tool,
// if any, and free the bus. The nRF24 claim and the Ethernet bring-up call this on the C5 first.
void yieldBus();

}  // namespace mantis::cc1101radio
