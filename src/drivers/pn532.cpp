// Mantis - PN532 NFC reader over I2C. See pn532.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "pn532.h"

#include <Arduino.h>
#include <Wire.h>

#include <cstring>

#include "drivers/i2c.h"
#include "hal/hal.h"

namespace mantis::pn532 {

namespace {

constexpr uint8_t kAddr = 0x24;         // 7-bit I2C address of the PN532 in I2C mode
constexpr uint8_t kHostToPn532 = 0xD4;  // TFI, host -> PN532
constexpr uint8_t kPn532ToHost = 0xD5;  // TFI, PN532 -> host

int8_t g_irq = hal::kNoPin;
bool g_present = false;
bool g_listening = false;
uint32_t g_fw = 0;

// Write a command frame: 00 00 FF LEN LCS TFI cmd... DCS 00.
bool writeCommand(const uint8_t* cmd, uint8_t len) {
    const uint8_t length = static_cast<uint8_t>(len + 1);  // TFI + command bytes
    uint8_t sum = kHostToPn532;
    Wire.beginTransmission(kAddr);
    Wire.write(static_cast<uint8_t>(0x00));  // preamble
    Wire.write(static_cast<uint8_t>(0x00));  // start code 1
    Wire.write(static_cast<uint8_t>(0xFF));  // start code 2
    Wire.write(length);
    Wire.write(static_cast<uint8_t>(~length + 1));  // length checksum
    Wire.write(kHostToPn532);
    for (uint8_t i = 0; i < len; ++i) {
        Wire.write(cmd[i]);
        sum = static_cast<uint8_t>(sum + cmd[i]);
    }
    Wire.write(static_cast<uint8_t>(~sum + 1));  // data checksum
    Wire.write(static_cast<uint8_t>(0x00));      // postamble
    return Wire.endTransmission() == 0;
}

// True once the PN532 has a frame ready: the IRQ line goes low, or (no IRQ wired) the status byte's
// low bit is set. Waits up to timeout.
bool waitReady(uint32_t timeout) {
    const uint32_t start = millis();
    if (g_irq != hal::kNoPin) {
        while (digitalRead(g_irq) != LOW) {
            if (millis() - start >= timeout) return false;
            delayMicroseconds(200);
        }
        return true;
    }
    while (millis() - start < timeout) {
        if (Wire.requestFrom(static_cast<uint16_t>(kAddr), static_cast<size_t>(1), true) == 1 &&
            (Wire.read() & 0x01)) {
            return true;
        }
        delay(1);
    }
    return false;
}

// Is a frame ready right now (non-blocking)?
bool ready() {
    if (g_irq != hal::kNoPin) return digitalRead(g_irq) == LOW;
    return Wire.requestFrom(static_cast<uint16_t>(kAddr), static_cast<size_t>(1), true) == 1 &&
           (Wire.read() & 0x01);
}

// Read the 6-byte ACK (00 00 FF 00 FF 00), preceded by the I2C status byte.
bool readAck() {
    uint8_t buf[7];
    if (Wire.requestFrom(static_cast<uint16_t>(kAddr), static_cast<size_t>(7), true) != 7) return false;
    for (int i = 0; i < 7; ++i) buf[i] = static_cast<uint8_t>(Wire.read());
    static const uint8_t kAck[6] = {0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00};
    return memcmp(buf + 1, kAck, 6) == 0;  // buf[0] is the status byte
}

// Read a response frame (the PN532 must already be ready). Fills data with the bytes after the TFI
// (the response code then its parameters). Returns false on a malformed frame.
bool readResponseNow(uint8_t* data, uint8_t maxData, uint8_t& dataLen) {
    uint8_t raw[40];
    const size_t got = Wire.requestFrom(static_cast<uint16_t>(kAddr), sizeof(raw), true);
    if (got < 7) return false;
    for (size_t i = 0; i < got; ++i) raw[i] = static_cast<uint8_t>(Wire.read());
    // raw[0] is the status byte; the frame follows. Find the start-code 0xFF.
    size_t f = 1;
    while (f < got && raw[f] != 0xFF) ++f;
    if (f + 3 >= got) return false;
    const uint8_t len = raw[f + 1];
    const uint8_t lcs = raw[f + 2];
    if (static_cast<uint8_t>(len + lcs) != 0 || len < 1) return false;
    if (raw[f + 3] != kPn532ToHost) return false;
    uint8_t payload = static_cast<uint8_t>(len - 1);  // response code + parameters
    if (f + 4 + payload > got) payload = static_cast<uint8_t>(got - (f + 4));
    if (payload > maxData) payload = maxData;
    for (uint8_t i = 0; i < payload; ++i) data[i] = raw[f + 4 + i];
    dataLen = payload;
    return true;
}

bool sendCommand(const uint8_t* cmd, uint8_t len, uint32_t ackTimeout) {
    if (!writeCommand(cmd, len)) return false;
    if (!waitReady(ackTimeout)) return false;
    return readAck();
}

// Send a command and read its response (blocking up to respTimeout for the result).
bool command(const uint8_t* cmd, uint8_t len, uint8_t* resp, uint8_t maxResp, uint8_t& respLen,
             uint32_t ackTimeout, uint32_t respTimeout) {
    if (!sendCommand(cmd, len, ackTimeout)) return false;
    if (!waitReady(respTimeout)) return false;
    return readResponseNow(resp, maxResp, respLen);
}

// Parse an InListPassiveTarget response (code 0x4B) into the target fields. Returns true on one target.
bool parseTarget(const uint8_t* resp, uint8_t rlen, uint8_t uid[10], uint8_t& uidLen, uint8_t& sak,
                 uint16_t& atqa) {
    if (rlen < 7 || resp[0] != 0x4B || resp[1] == 0) return false;  // code / NbTg
    // resp[2]=Tg, resp[3..4]=ATQA (SENS_RES), resp[5]=SAK (SEL_RES), resp[6]=NFCID length, resp[7..]=UID
    atqa = static_cast<uint16_t>((resp[3] << 8) | resp[4]);
    sak = resp[5];
    uint8_t idlen = resp[6];
    if (idlen > 10) idlen = 10;
    if (7 + idlen > rlen) idlen = static_cast<uint8_t>(rlen - 7);
    for (uint8_t i = 0; i < idlen; ++i) uid[i] = resp[7 + i];
    uidLen = idlen;
    return true;
}

}  // namespace

bool begin() {
    g_present = false;
    g_listening = false;
    g_fw = 0;
    g_irq = static_cast<int8_t>(hal::board().nfc.irq);
    if (!i2c::ready()) return false;
    if (g_irq != hal::kNoPin) pinMode(g_irq, INPUT_PULLUP);

    uint8_t resp[20];
    uint8_t rlen = 0;
    const uint8_t fwCmd = 0x02;  // GetFirmwareVersion
    if (!command(&fwCmd, 1, resp, sizeof(resp), rlen, 60, 120)) return false;
    if (rlen < 5 || resp[0] != 0x03) return false;  // response code 0x03: IC, Ver, Rev, Support
    g_fw = (static_cast<uint32_t>(resp[1]) << 24) | (static_cast<uint32_t>(resp[2]) << 16) |
           (static_cast<uint32_t>(resp[3]) << 8) | resp[4];

    // SAMConfiguration: normal mode, 1 s virtual-card timeout (ignored here), IRQ on if wired.
    const uint8_t sam[4] = {0x14, 0x01, 0x14, static_cast<uint8_t>(g_irq != hal::kNoPin ? 0x01 : 0x00)};
    if (!command(sam, sizeof(sam), resp, sizeof(resp), rlen, 60, 120)) return false;  // expect code 0x15
    g_present = true;
    return true;
}

bool present() { return g_present; }
uint32_t firmwareVersion() { return g_fw; }

bool listen() {
    if (!g_present) return false;
    const uint8_t cmd[3] = {0x4A, 0x01, 0x00};  // InListPassiveTarget, 1 target, 106 kbps type A
    if (!sendCommand(cmd, sizeof(cmd), 60)) return false;  // reads and discards the ACK
    g_listening = true;
    return true;
}

int poll(uint8_t uid[10], uint8_t& uidLen, uint8_t& sak, uint16_t& atqa) {
    uidLen = 0;
    if (!g_listening || !ready()) return 0;  // still waiting for a card
    g_listening = false;
    uint8_t resp[28];
    uint8_t rlen = 0;
    if (!readResponseNow(resp, sizeof(resp), rlen)) return -1;
    if (!parseTarget(resp, rlen, uid, uidLen, sak, atqa)) return -1;
    return 1;
}

bool readTargetA(uint8_t uid[10], uint8_t& uidLen, uint8_t& sak, uint16_t& atqa, uint32_t timeoutMs) {
    if (!listen()) return false;
    const uint32_t start = millis();
    while (millis() - start < timeoutMs) {
        const int r = poll(uid, uidLen, sak, atqa);
        if (r == 1) return true;
        if (r < 0) return false;
        delay(10);
    }
    return false;  // no card within the timeout (a listen stays armed on the PN532)
}

}  // namespace mantis::pn532
