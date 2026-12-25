// Mantis - low-level Semtech SX1262 LoRa SPI access, for the lora tool (long-range radio).
//
// Just the command, register and status access over SPI, plus the one-owner arbiter the C5 uses to
// share its single SPI host between the W5500, the nRF24, the CC1101 and this SX1262 (one radio at a
// time). The tool builds its modes (CW probe, LoRa TX/RX, RSSI) on top of these primitives. Pins come
// from the board profile; begin() returns false when the board has no LoRa pins.
//
// SX126x SPI rules: before each command the master waits for the module's BUSY line to go low; a
// command is an opcode byte followed by its parameters, framed by NSS. Register read/write works in
// STDBY_RC (the internal 13 MHz RC oscillator), so the presence probe needs neither the TCXO nor the
// antenna RF switch - it is a pure SPI read-back, the SX1262 equivalent of the CC1101 VERSION read.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::sx1262radio {

// SX126x command opcodes (the subset the probe/driver uses).
constexpr uint8_t kCmdGetStatus         = 0xC0;
constexpr uint8_t kCmdWriteRegister     = 0x0D;
constexpr uint8_t kCmdReadRegister      = 0x1D;
constexpr uint8_t kCmdSetStandby        = 0x80;
constexpr uint8_t kCmdGetDeviceErrors   = 0x17;
constexpr uint8_t kCmdClearDeviceErrors = 0x07;
constexpr uint8_t kCmdSetDio3AsTcxoCtrl = 0x97;
constexpr uint8_t kCmdCalibrate         = 0x89;
constexpr uint8_t kCmdCalibrateImage    = 0x98;
constexpr uint8_t kCmdSetPacketType     = 0x8A;
constexpr uint8_t kCmdSetRfFrequency    = 0x86;
constexpr uint8_t kCmdSetModulationParams = 0x8B;
constexpr uint8_t kCmdSetRx             = 0x82;
constexpr uint8_t kCmdGetRssiInst       = 0x15;
constexpr uint8_t kCmdSetDioIrqParams   = 0x08;
constexpr uint8_t kCmdGetIrqStatus      = 0x12;
constexpr uint8_t kCmdClearIrqStatus    = 0x02;
constexpr uint8_t kCmdGetPacketStatus   = 0x14;
constexpr uint8_t kCmdSetPacketParams     = 0x8C;
constexpr uint8_t kCmdSetBufferBaseAddress = 0x8F;
constexpr uint8_t kCmdGetRxBufferStatus   = 0x13;
constexpr uint8_t kCmdReadBuffer          = 0x1E;
constexpr uint8_t kCmdSetCadParams        = 0x88;
constexpr uint8_t kCmdSetCad              = 0xC5;
constexpr uint8_t kCmdSetPaConfig         = 0x95;
constexpr uint8_t kCmdSetTxParams         = 0x8E;
constexpr uint8_t kCmdWriteBuffer         = 0x0E;
constexpr uint8_t kCmdSetTx               = 0x83;
constexpr uint8_t kCmdSetDio2AsRfSwitchCtrl = 0x9D;

constexpr uint16_t kIrqTxDone           = 0x0001;  // a packet was sent
constexpr uint16_t kIrqRxDone           = 0x0002;  // a packet was demodulated
constexpr uint16_t kIrqPreambleDetected = 0x0004;  // a LoRa preamble was seen (independent of the sync word)
constexpr uint16_t kIrqHeaderValid      = 0x0010;  // a LoRa explicit header decoded
constexpr uint16_t kIrqHeaderErr        = 0x0020;  // LoRa header could not be decoded
constexpr uint16_t kIrqCrcErr           = 0x0040;  // the received packet failed its CRC
constexpr uint16_t kIrqCadDone          = 0x0080;  // a channel-activity detection finished
constexpr uint16_t kIrqCadDetected      = 0x0100;  // ...and found LoRa symbols at the configured SF
constexpr uint16_t kIrqTimeout          = 0x0200;  // an RX with a timeout ended without a packet

// SetCadParams: how many symbols the detector correlates, and where the chip goes after it. CAD looks
// for LoRa chirps at one SF (preamble or payload, whatever the sync word), so it tells which SF is in use.
constexpr uint8_t kCadSymbols2 = 0x01;
constexpr uint8_t kCadSymbols4 = 0x02;
constexpr uint8_t kCadSymbols8 = 0x03;
constexpr uint8_t kCadExitStandby = 0x00;  // CAD_ONLY: back to STDBY_RC when done

constexpr uint8_t kPacketTypeLora = 0x01;  // SetPacketType: GFSK 0x00, LoRa 0x01

// LoRa modulation-parameter codes (SetModulationParams).
constexpr uint8_t kLoraSf7    = 0x07;
// Bandwidth codes: 0x00=7.8k, 0x08=10.4k, 0x01=15.6k, 0x09=20.8k, 0x02=31.25k, 0x0A=41.7k, 0x03=62.5k,
// 0x04=125k, 0x05=250k, 0x06=500k.
constexpr uint8_t kLoraBw125  = 0x04;
constexpr uint8_t kLoraCr45   = 0x01;  // 4/5 (0x02=4/6, 0x03=4/7, 0x04=4/8)

// SetDio3AsTcxoCtrl voltage codes (DIO3 supplies the TCXO; the Core1262 has a TCXO, not a bare crystal).
constexpr uint8_t kTcxo1_6V = 0x00;
constexpr uint8_t kTcxo1_7V = 0x01;
constexpr uint8_t kTcxo1_8V = 0x02;
constexpr uint8_t kTcxo2_2V = 0x03;
constexpr uint8_t kTcxo2_4V = 0x04;
constexpr uint8_t kTcxo2_7V = 0x05;
constexpr uint8_t kTcxo3_0V = 0x06;
constexpr uint8_t kTcxo3_3V = 0x07;

// GetDeviceErrors OpError bits (0 = no error latched).
constexpr uint16_t kErrXoscStart = 1u << 5;  // XOSC failed to start: usually the wrong TCXO voltage

// SetStandby parameter: STDBY_RC uses the 13 MHz RC oscillator (no TCXO/XTAL needed - good for a probe).
constexpr uint8_t kStandbyRc   = 0x00;
constexpr uint8_t kStandbyXosc = 0x01;

// A register with a known default, read/write, used as a scratch for the presence test: the LoRa sync
// word, 2 bytes at 0x0740/0x0741 (default 0x14 0x24).
constexpr uint16_t kRegLoraSyncWord = 0x0740;

bool begin();      // sets up the pins from the board profile; false if no LoRa pins
bool available();  // begin() set the pins up
bool detected();   // the cached result of the startup self-probe (no bus needed)
bool present();    // a register write/read-back succeeded (the bus must be held: call claim() first)
bool holding();    // the SX1262 holds the shared SPI host right now
// A fresh write/read-back for the Diagnostics screen: takes the shared bus, probes, hands it back. Call
// it only when no driver holds the bus (taking it stops the others); while the SX1262 holds it, the
// last result.
bool probe();

int busyPin();
int dio1Pin();

// Wait for the module's BUSY line to go low (chip ready for the next command). Returns false on timeout.
// A no-op returning true if BUSY is not wired.
bool waitBusy(uint32_t timeoutMs = 20);

void reset();  // pulse NRESET if it is wired; a no-op when NRESET is tied to the board EN (kNoPin)

// Low-level SPI access. The shared bus must be held (claim() first).
void command(uint8_t opcode, const uint8_t* params, size_t n);  // write opcode + params
void writeRegister(uint16_t addr, const uint8_t* data, size_t len);
void readRegister(uint16_t addr, uint8_t* data, size_t len);
uint8_t getStatus();          // the chip status byte (mode in bits 6:4, command status in bits 3:1)
uint16_t getDeviceErrors();   // the OpError bit field (0 = no errors latched)
void clearDeviceErrors();

// Oscillator bring-up (needs the TCXO, so only after setDio3AsTcxoCtrl). `voltageCode` is one of the
// kTcxo*V constants; `timeout15us` is how long the chip waits for the TCXO to settle, in 15.625 us steps.
void setDio3AsTcxoCtrl(uint8_t voltageCode, uint32_t timeout15us);
void calibrate(uint8_t blocks);  // 0x7F = all blocks; starts the XOSC and recalibrates

// RF bring-up for a passive receive / RSSI read at a LoRa frequency (no transmit). The bus must be held.
void setPacketTypeLora();
void setRfFrequency(uint32_t hz);                                 // 150-960 MHz; 32 MHz reference step
void calibrateImage(uint8_t freq1, uint8_t freq2);                // image-reject cal for the band
void setModulationParamsLora(uint8_t sf, uint8_t bw, uint8_t cr, uint8_t lowDataRateOpt);
void setRx(uint32_t timeout24);   // 0xFFFFFF = continuous RX; needs the antenna switch on RX (setRxen)
int rssiInstDbm();                // instantaneous RSSI in dBm (valid only while in RX)
void setRxen(bool on);            // drive the antenna RF switch to the RX path (RXEN pin)

// Interrupt status (for counting demodulated packets while in RX).
void setDioIrqParams(uint16_t irqMask, uint16_t dio1Mask, uint16_t dio2Mask, uint16_t dio3Mask);
uint16_t getIrqStatus();
void clearIrqStatus(uint16_t mask);
void getPacketStatusLora(int& rssiDbm, int& snrDb);  // RSSI/SNR of the last LoRa packet

// LoRa packet receive (for the sniffer). setPacketParamsLora configures the frame (preamble length,
// explicit/implicit header, max payload, CRC, IQ); setSyncWordLora sets the network sync word (0x12
// private, 0x34 public/LoRaWAN, 0x2B Meshtastic); after an RxDone, readRxPacket reads the payload and
// returns its length (0 if none), with the base address set once by setBufferBaseAddress.
void setBufferBaseAddress(uint8_t txBase, uint8_t rxBase);
void setPacketParamsLora(uint16_t preamble, uint8_t explicitHeader, uint8_t payloadLen, uint8_t crcOn,
                         uint8_t invertIq);
void setSyncWordLora(uint8_t sw);
uint8_t readRxPacket(uint8_t* buf, uint8_t maxLen);  // reads the last received LoRa payload; returns len

// Channel-activity detection at the SF set by setModulationParamsLora: setCadParams once, then setCad()
// starts one detection; CadDone (and CadDetected if LoRa symbols were found) come back in the IRQ status.
// detPeak/detMin are the correlation thresholds (Semtech AN1200.48); timeout24 is used only by CAD_RX.
void setCadParams(uint8_t symbols, uint8_t detPeak, uint8_t detMin, uint8_t exitMode, uint32_t timeout24);
void setCad();

// LoRa transmit. The Core1262 routes the RF switch's TX side (TXEN) to DIO2, so setDio2AsRfSwitchCtrl(true)
// lets the chip raise it during TX by itself; the RX side (RXEN) is ours and must be low while sending.
// setTxPowerDbm sets the PA (the SX1262 high-power PA) and the output power, -9..22 dBm, with the PA
// settings of the datasheet table for that level and the over-current limit at 140 mA. writeTxBuffer
// loads the payload at the TX base address 0; setTx starts the transmission (timeout24 in 15.625 us
// steps, 0 = none); TxDone (or Timeout) comes back in the IRQ status.
void setDio2AsRfSwitchCtrl(bool on);
void setTxPowerDbm(int8_t dbm);
void writeTxBuffer(const uint8_t* data, uint8_t len);
void setTx(uint32_t timeout24);

uint8_t lastStatus();                // the status byte read during the last present() probe
void lastReadback(uint8_t out[2]);   // the two bytes read back during the last present() probe

// One-owner arbiter (like the CC1101 / nRF24): claim() stops the previous owner, brings the wired
// Ethernet down and stops the nRF24 and the CC1101 if any held the shared SPI host, then takes it;
// release() hands it back.
using StopFn = void (*)();
void claim(StopFn stop);
void release(StopFn stop);

// Give the shared SPI host up for another driver (the W5500, nRF24 or CC1101): stop the active LoRa
// tool, if any, and free the bus.
void yieldBus();

}  // namespace mantis::sx1262radio
