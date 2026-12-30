// Mantis - low-level Semtech SX1262 LoRa SPI access. See sx1262_radio.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "sx1262_radio.h"

#include <Arduino.h>
#include <SPI.h>

#include "drivers/cc1101_radio.h"  // the C5 shares one SPI host between the W5500, nRF24, CC1101 and this
#include "drivers/nrf24_radio.h"
#include "hal/hal.h"
#include "tools/ethernet/ethernet.h"

namespace mantis::sx1262radio {

namespace {

constexpr uint32_t kSpiHz = 1000000;  // 1 MHz: safe on the C5's dupont wires (as the W5500/nRF24/CC1101)

SPIClass* g_spi = nullptr;
hal::SpiBus g_bus{};
int8_t g_nss = hal::kNoPin;
int8_t g_busy = hal::kNoPin;
int8_t g_dio1 = hal::kNoPin;
int8_t g_rxen = hal::kNoPin;
int8_t g_reset = hal::kNoPin;
bool g_pinsOk = false;
bool g_present = false;
bool g_busUp = false;
uint8_t g_status = 0;
uint8_t g_readback[2] = {0, 0};
StopFn g_owner = nullptr;

uint8_t arduinoBus(hal::SpiHost host) {
#if defined(HSPI)
    return host == hal::SpiHost::Secondary ? HSPI : FSPI;
#else
    (void)host;
    return FSPI;  // the ESP32-C5 has one general-purpose SPI controller
#endif
}

// Take the shared SPI host for the SX1262. The C5 has a single SPI peripheral (FSPI) that the W5500, the
// nRF24 and the CC1101 also use, and only one driver can own it: bring the wired Ethernet down and stop
// the nRF24 and the CC1101 first, and hold their chip-selects high so none floats the shared MISO. A
// no-op if we already hold it.
void busAcquire() {
    if (g_busUp) return;
    if (hal::has(hal::CapEthernet) && ethernet::started()) ethernet::down();
    nrf24radio::yieldBus();    // stop the nRF24 tool and free its SPIClass on the shared host
    cc1101radio::yieldBus();   // stop the CC1101 tool and free its SPIClass on the shared host
    const hal::BoardDef& b = hal::board();
    if (hal::has(hal::CapEthernet) && b.ethernet.cs != hal::kNoPin) {
        pinMode(b.ethernet.cs, OUTPUT);
        digitalWrite(b.ethernet.cs, HIGH);
    }
    if (b.nrf24.csn != hal::kNoPin) {
        pinMode(b.nrf24.csn, OUTPUT);
        digitalWrite(b.nrf24.csn, HIGH);
    }
    if (b.cc1101.csn != hal::kNoPin) {
        pinMode(b.cc1101.csn, OUTPUT);
        digitalWrite(b.cc1101.csn, HIGH);
    }
    if (g_spi == nullptr) g_spi = new SPIClass(arduinoBus(g_bus.host));
    g_spi->begin(g_bus.sck, g_bus.miso, g_bus.mosi, g_nss);
    hal::busPads(g_bus, g_nss);  // the board's drive strength on the shared bus (BusPadsDef)
    digitalWrite(g_nss, HIGH);
    g_busUp = true;
}

// Hand the shared SPI host back (frees it so the W5500, the nRF24 or the CC1101 can take it). A no-op if
// not held.
void busRelease() {
    if (!g_busUp) return;
    if (g_spi) g_spi->end();
    g_busUp = false;
}

}  // namespace

bool waitBusy(uint32_t timeoutMs) {
    if (g_busy == hal::kNoPin) return true;
    const uint32_t start = millis();
    while (digitalRead(g_busy) == HIGH) {
        if (millis() - start >= timeoutMs) return false;
        delayMicroseconds(100);
    }
    return true;
}

void reset() {
    // The Core1262's NRESET is tied to the board EN on Mantis (no reset GPIO): the module resets with the
    // C5 at power-on. Pulse NRESET only when a board wires it to a GPIO.
    if (g_reset == hal::kNoPin) return;
    pinMode(g_reset, OUTPUT);
    digitalWrite(g_reset, LOW);
    delay(2);
    digitalWrite(g_reset, HIGH);
    delay(5);
    waitBusy(20);
}

void command(uint8_t opcode, const uint8_t* params, size_t n) {
    if (!g_busUp || g_spi == nullptr) return;
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(opcode);
    for (size_t i = 0; i < n; ++i) g_spi->transfer(params[i]);
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
}

void writeRegister(uint16_t addr, const uint8_t* data, size_t len) {
    if (!g_busUp || g_spi == nullptr) return;
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(kCmdWriteRegister);
    g_spi->transfer(static_cast<uint8_t>(addr >> 8));
    g_spi->transfer(static_cast<uint8_t>(addr & 0xFF));
    for (size_t i = 0; i < len; ++i) g_spi->transfer(data[i]);
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
}

void readRegister(uint16_t addr, uint8_t* data, size_t len) {
    if (!g_busUp || g_spi == nullptr) return;
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(kCmdReadRegister);
    g_spi->transfer(static_cast<uint8_t>(addr >> 8));
    g_spi->transfer(static_cast<uint8_t>(addr & 0xFF));
    g_spi->transfer(0x00);  // one NOP byte returns the status before the register data
    for (size_t i = 0; i < len; ++i) data[i] = g_spi->transfer(0x00);
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
}

uint8_t getStatus() {
    if (!g_busUp || g_spi == nullptr) return 0xFF;
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(kCmdGetStatus);
    const uint8_t s = g_spi->transfer(0x00);
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
    return s;
}

uint16_t getDeviceErrors() {
    if (!g_busUp || g_spi == nullptr) return 0xFFFF;
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(kCmdGetDeviceErrors);
    g_spi->transfer(0x00);  // NOP (status)
    const uint8_t hi = g_spi->transfer(0x00);
    const uint8_t lo = g_spi->transfer(0x00);
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
    return static_cast<uint16_t>((hi << 8) | lo);
}

void clearDeviceErrors() {
    const uint8_t params[2] = {0x00, 0x00};
    command(kCmdClearDeviceErrors, params, 2);
}

void setDio3AsTcxoCtrl(uint8_t voltageCode, uint32_t timeout15us) {
    const uint8_t params[4] = {voltageCode, static_cast<uint8_t>((timeout15us >> 16) & 0xFF),
                               static_cast<uint8_t>((timeout15us >> 8) & 0xFF),
                               static_cast<uint8_t>(timeout15us & 0xFF)};
    command(kCmdSetDio3AsTcxoCtrl, params, 4);
}

void calibrate(uint8_t blocks) { command(kCmdCalibrate, &blocks, 1); }

void setPacketTypeLora() {
    const uint8_t t = kPacketTypeLora;
    command(kCmdSetPacketType, &t, 1);
}

void setRfFrequency(uint32_t hz) {
    // reg = hz * 2^25 / 32 MHz (the SX1262 frequency step with a 32 MHz reference).
    const uint32_t reg = static_cast<uint32_t>((static_cast<uint64_t>(hz) << 25) / 32000000ULL);
    const uint8_t params[4] = {static_cast<uint8_t>((reg >> 24) & 0xFF), static_cast<uint8_t>((reg >> 16) & 0xFF),
                               static_cast<uint8_t>((reg >> 8) & 0xFF), static_cast<uint8_t>(reg & 0xFF)};
    command(kCmdSetRfFrequency, params, 4);
}

void calibrateImage(uint8_t freq1, uint8_t freq2) {
    const uint8_t params[2] = {freq1, freq2};
    command(kCmdCalibrateImage, params, 2);
}

void setModulationParamsLora(uint8_t sf, uint8_t bw, uint8_t cr, uint8_t lowDataRateOpt) {
    const uint8_t params[4] = {sf, bw, cr, lowDataRateOpt};
    command(kCmdSetModulationParams, params, 4);
}

void setRx(uint32_t timeout24) {
    const uint8_t params[3] = {static_cast<uint8_t>((timeout24 >> 16) & 0xFF),
                               static_cast<uint8_t>((timeout24 >> 8) & 0xFF),
                               static_cast<uint8_t>(timeout24 & 0xFF)};
    command(kCmdSetRx, params, 3);
}

void setCadParams(uint8_t symbols, uint8_t detPeak, uint8_t detMin, uint8_t exitMode, uint32_t timeout24) {
    const uint8_t p[7] = {symbols, detPeak, detMin, exitMode,
                          static_cast<uint8_t>((timeout24 >> 16) & 0xFF),
                          static_cast<uint8_t>((timeout24 >> 8) & 0xFF),
                          static_cast<uint8_t>(timeout24 & 0xFF)};
    command(kCmdSetCadParams, p, 7);
}

void setCad() { command(kCmdSetCad, nullptr, 0); }

void setDio2AsRfSwitchCtrl(bool on) {
    const uint8_t p = on ? 0x01 : 0x00;
    command(kCmdSetDio2AsRfSwitchCtrl, &p, 1);
}

void setTxPowerDbm(int8_t dbm) {
    if (dbm > 22) dbm = 22;
    if (dbm < -9) dbm = -9;
    // SetPaConfig (paDutyCycle, hpMax, deviceSel 0 = SX1262, paLut 1). For 22, 20, 17 and 14 dBm the
    // datasheet's optimal settings, with 22 in SetTxParams; for any other level the full-power settings
    // with the level itself in SetTxParams (correct output, a little less efficient).
    uint8_t duty = 0x04, hpMax = 0x07, power = static_cast<uint8_t>(dbm);
    if (dbm == 22) { duty = 0x04; hpMax = 0x07; power = 22; }
    else if (dbm == 20) { duty = 0x03; hpMax = 0x05; power = 22; }
    else if (dbm == 17) { duty = 0x02; hpMax = 0x03; power = 22; }
    else if (dbm == 14) { duty = 0x02; hpMax = 0x02; power = 22; }
    const uint8_t pa[4] = {duty, hpMax, 0x00, 0x01};
    command(kCmdSetPaConfig, pa, 4);
    const uint8_t ocp = 0x38;  // over-current protection 140 mA (the SX1262 value after SetPaConfig)
    writeRegister(0x08E7, &ocp, 1);
    const uint8_t tx[2] = {power, 0x04};  // ramp time 200 us
    command(kCmdSetTxParams, tx, 2);
}

void writeTxBuffer(const uint8_t* data, uint8_t len) {
    if (!g_busUp || g_spi == nullptr) return;
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(kCmdWriteBuffer);
    g_spi->transfer(0x00);  // offset: the TX base address (0)
    for (uint8_t i = 0; i < len; ++i) g_spi->transfer(data[i]);
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
}

void setTx(uint32_t timeout24) {
    const uint8_t params[3] = {static_cast<uint8_t>((timeout24 >> 16) & 0xFF),
                               static_cast<uint8_t>((timeout24 >> 8) & 0xFF),
                               static_cast<uint8_t>(timeout24 & 0xFF)};
    command(kCmdSetTx, params, 3);
}

int rssiInstDbm() {
    if (!g_busUp || g_spi == nullptr) return 0;
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(kCmdGetRssiInst);
    g_spi->transfer(0x00);  // NOP (status)
    const uint8_t raw = g_spi->transfer(0x00);
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
    return -static_cast<int>(raw) / 2;  // SX126x: RSSI[dBm] = -rawValue / 2
}

void setRxen(bool on) {
    if (g_rxen != hal::kNoPin) digitalWrite(g_rxen, on ? HIGH : LOW);
}

void setBufferBaseAddress(uint8_t txBase, uint8_t rxBase) {
    const uint8_t p[2] = {txBase, rxBase};
    command(kCmdSetBufferBaseAddress, p, 2);
}

void setPacketParamsLora(uint16_t preamble, uint8_t explicitHeader, uint8_t payloadLen, uint8_t crcOn,
                         uint8_t invertIq) {
    // PacketParam: preambleLen(2), headerType(1: 0=explicit,1=implicit), payloadLen(1), crcType(1), iq(1)
    const uint8_t p[6] = {static_cast<uint8_t>(preamble >> 8), static_cast<uint8_t>(preamble & 0xFF),
                          static_cast<uint8_t>(explicitHeader ? 0x00 : 0x01), payloadLen,
                          static_cast<uint8_t>(crcOn ? 0x01 : 0x00), static_cast<uint8_t>(invertIq ? 0x01 : 0x00)};
    command(kCmdSetPacketParams, p, 6);
}

void setSyncWordLora(uint8_t sw) {
    // The SX126x stores the 1-byte LoRa sync word expanded over the two sync-word registers as
    // (hi|0x04),(lo<<4|0x04): 0x12 -> 0x14 0x24 (private), 0x34 -> 0x34 0x44 (public), 0x2B -> 0x24 0xB4.
    const uint8_t regs[2] = {static_cast<uint8_t>((sw & 0xF0) | 0x04),
                             static_cast<uint8_t>(((sw & 0x0F) << 4) | 0x04)};
    writeRegister(kRegLoraSyncWord, regs, 2);
}

uint8_t readRxPacket(uint8_t* buf, uint8_t maxLen) {
    if (!g_busUp || g_spi == nullptr) return 0;
    // GetRxBufferStatus: NOP, payloadLengthRx, rxStartBufferPointer.
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(kCmdGetRxBufferStatus);
    g_spi->transfer(0x00);  // NOP (status)
    const uint8_t len = g_spi->transfer(0x00);
    const uint8_t start = g_spi->transfer(0x00);
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
    const uint8_t n = len > maxLen ? maxLen : len;
    // ReadBuffer: offset, NOP, then the payload bytes.
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(kCmdReadBuffer);
    g_spi->transfer(start);
    g_spi->transfer(0x00);  // NOP (status)
    for (uint8_t i = 0; i < n; ++i) buf[i] = g_spi->transfer(0x00);
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
    return n;
}

void setDioIrqParams(uint16_t irqMask, uint16_t dio1Mask, uint16_t dio2Mask, uint16_t dio3Mask) {
    const uint8_t p[8] = {static_cast<uint8_t>(irqMask >> 8),  static_cast<uint8_t>(irqMask & 0xFF),
                          static_cast<uint8_t>(dio1Mask >> 8), static_cast<uint8_t>(dio1Mask & 0xFF),
                          static_cast<uint8_t>(dio2Mask >> 8), static_cast<uint8_t>(dio2Mask & 0xFF),
                          static_cast<uint8_t>(dio3Mask >> 8), static_cast<uint8_t>(dio3Mask & 0xFF)};
    command(kCmdSetDioIrqParams, p, 8);
}

uint16_t getIrqStatus() {
    if (!g_busUp || g_spi == nullptr) return 0;
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(kCmdGetIrqStatus);
    g_spi->transfer(0x00);  // NOP (status)
    const uint8_t hi = g_spi->transfer(0x00);
    const uint8_t lo = g_spi->transfer(0x00);
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
    return static_cast<uint16_t>((hi << 8) | lo);
}

void clearIrqStatus(uint16_t mask) {
    const uint8_t p[2] = {static_cast<uint8_t>(mask >> 8), static_cast<uint8_t>(mask & 0xFF)};
    command(kCmdClearIrqStatus, p, 2);
}

void getPacketStatusLora(int& rssiDbm, int& snrDb) {
    rssiDbm = 0;
    snrDb = 0;
    if (!g_busUp || g_spi == nullptr) return;
    waitBusy(20);
    g_spi->beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(g_nss, LOW);
    g_spi->transfer(kCmdGetPacketStatus);
    g_spi->transfer(0x00);  // NOP (status)
    const uint8_t rssiPkt = g_spi->transfer(0x00);
    const uint8_t snrPkt = g_spi->transfer(0x00);
    g_spi->transfer(0x00);  // signalRssiPkt (unused)
    digitalWrite(g_nss, HIGH);
    g_spi->endTransaction();
    rssiDbm = -static_cast<int>(rssiPkt) / 2;             // LoRa: RssiPkt[dBm] = -rssiPkt / 2
    snrDb = static_cast<int>(static_cast<int8_t>(snrPkt)) / 4;  // SnrPkt is signed, in 0.25 dB steps
}

bool present() {
    if (!g_busUp || g_spi == nullptr) return false;
    if (!waitBusy(20)) {           // BUSY stuck high: chip not powered / miswired / held in reset
        g_status = 0xFF;
        g_readback[0] = g_readback[1] = 0;
        return false;
    }
    const uint8_t stby = kStandbyRc;
    command(kCmdSetStandby, &stby, 1);  // a known state that needs no TCXO
    const uint8_t test[2] = {0xAB, 0xCD};
    writeRegister(kRegLoraSyncWord, test, 2);
    uint8_t rb[2] = {0, 0};
    readRegister(kRegLoraSyncWord, rb, 2);
    g_readback[0] = rb[0];
    g_readback[1] = rb[1];
    g_status = getStatus();
    const uint8_t def[2] = {0x14, 0x24};  // restore the default sync word so we leave it clean
    writeRegister(kRegLoraSyncWord, def, 2);
    return rb[0] == 0xAB && rb[1] == 0xCD;
}

bool begin() {
    const hal::LoraDef& d = hal::board().lora;
    if (d.nss == hal::kNoPin) return false;
    if (g_pinsOk) return true;
    g_bus = d.bus;
    g_nss = d.nss;
    g_busy = d.busy;
    g_dio1 = d.dio1;
    g_rxen = d.rxen;
    g_reset = d.reset;
    pinMode(g_nss, OUTPUT);
    digitalWrite(g_nss, HIGH);  // deselected at rest (keeps it off the shared MISO)
    if (g_busy != hal::kNoPin) pinMode(g_busy, INPUT);
    if (g_dio1 != hal::kNoPin) pinMode(g_dio1, INPUT);
    if (g_rxen != hal::kNoPin) {
        pinMode(g_rxen, OUTPUT);
        digitalWrite(g_rxen, LOW);  // antenna RF switch off while idle (safe; set per TX/RX later)
    }
    g_pinsOk = true;
    // Probe once: take the bus, (reset if wired), read a register back, then hand the bus back.
    busAcquire();
    reset();
    g_present = present();
    busRelease();
    return true;
}

bool available() { return g_pinsOk; }
bool detected() { return g_present; }
bool holding() { return g_busUp; }

bool probe() {
    if (!g_pinsOk) return false;
    if (g_busUp) return g_present;  // a tool has the radio: its own start probed it
    busAcquire();
    g_present = present();
    busRelease();
    return g_present;
}

int busyPin() { return g_busy; }
int dio1Pin() { return g_dio1; }

uint8_t lastStatus() { return g_status; }

void lastReadback(uint8_t out[2]) {
    out[0] = g_readback[0];
    out[1] = g_readback[1];
}

void claim(StopFn stop) {
    if (g_owner != nullptr && g_owner != stop) {
        StopFn prev = g_owner;
        g_owner = nullptr;
        prev();  // stop the previous owner
    }
    busAcquire();  // take the shared SPI host (brings Ethernet down / stops the nRF24 and CC1101)
    g_owner = stop;
}

void release(StopFn stop) {
    if (g_owner == stop) {
        g_owner = nullptr;
        if (g_busUp && g_spi) {
            const uint8_t stby = kStandbyRc;
            command(kCmdSetStandby, &stby, 1);  // leave the radio in low-power standby
        }
        if (g_rxen != hal::kNoPin) digitalWrite(g_rxen, LOW);  // antenna RF switch off
        busRelease();
    }
}

void yieldBus() {
    if (g_owner != nullptr) {
        StopFn prev = g_owner;
        g_owner = nullptr;
        prev();
    }
    busRelease();
}

}  // namespace mantis::sx1262radio
