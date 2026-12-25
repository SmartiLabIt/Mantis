// Mantis - low-level nRF24L01+ SPI access, shared by the 2.4 GHz scanner and the Mousejack detector.
//
// Just the register and FIFO access over SPI, plus CE control and a one-owner arbiter: the radio does
// one job at a time, so a tool claims it (stopping the previous owner) before it configures a mode.
// Each tool builds its own mode (carrier scan, promiscuous capture) on top of these primitives. The
// pins come from the board profile; begin() returns false when the board has no nRF24 pins.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::nrf24radio {

// Registers.
constexpr uint8_t kConfig = 0x00;
constexpr uint8_t kEnAa = 0x01;
constexpr uint8_t kEnRxaddr = 0x02;
constexpr uint8_t kSetupAw = 0x03;
constexpr uint8_t kRfCh = 0x05;
constexpr uint8_t kRfSetup = 0x06;
constexpr uint8_t kStatus = 0x07;
constexpr uint8_t kRpd = 0x09;
constexpr uint8_t kRxAddrP0 = 0x0A;
constexpr uint8_t kRxPwP0 = 0x11;

constexpr uint8_t kTxAddr = 0x10;
constexpr uint8_t kSetupRetr = 0x04;

// Commands.
constexpr uint8_t kCmdReadRxPayload = 0x61;
constexpr uint8_t kCmdWriteTxPayload = 0xA0;
constexpr uint8_t kCmdWriteTxPayloadNoAck = 0xB0;
constexpr uint8_t kCmdFlushRx = 0xE2;
constexpr uint8_t kCmdFlushTx = 0xE1;
constexpr uint8_t kCmdReuseTxPl = 0xE3;

constexpr uint8_t kStatusRxDr = 0x40;  // STATUS bit: data ready in the RX FIFO
constexpr uint8_t kStatusTxDs = 0x20;  // STATUS bit: packet transmitted
constexpr uint8_t kStatusMaxRt = 0x10; // STATUS bit: max retransmits reached

bool begin();                   // sets up SPI + CE/CSN from the board profile; false if no nRF24 pins
bool available();               // begin() set the bus up
bool present();                 // a register read-back matched (the radio answered on SPI); when
                                // the bus is not ours, the result of the last probe
bool detected();                // the result of the last read-back, no bus needed
bool holding();                 // the nRF24 holds the shared SPI host right now
// A fresh read-back for the Diagnostics screen: takes the shared bus, reads, hands it back. Call it
// only when no driver holds the bus (taking it stops the others); while the nRF24 holds it, the last
// result.
bool probe();

uint8_t readReg(uint8_t reg);
void writeReg(uint8_t reg, uint8_t value);
void writeRegBuf(uint8_t reg, const uint8_t* data, size_t len);
uint8_t command(uint8_t cmd);                  // returns the STATUS byte
void readRxPayload(uint8_t* buf, size_t len);  // R_RX_PAYLOAD
void writeCmdBuf(uint8_t cmd, const uint8_t* data, size_t len);  // W_TX_PAYLOAD and the like
void ce(bool on);

// One-owner arbiter (like the Wi-Fi radio): claim() stops the previous owner first and takes the
// shared SPI host (bringing the wired Ethernet down, since the C5 has one SPI peripheral for both);
// release() drops CE and hands the SPI host back if `stop` still owns it.
using StopFn = void (*)();
void claim(StopFn stop);
void release(StopFn stop);

// Give the shared SPI host up for another driver (the W5500): stop the active nRF24 tool, if any, and
// free the bus. The wired-Ethernet bring-up calls this on the C5 before it takes the SPI host.
void yieldBus();

}  // namespace mantis::nrf24radio
