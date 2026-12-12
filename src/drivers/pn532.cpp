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
int8_t g_rst = hal::kNoPin;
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

// True once the PN532 has a frame ready. Checks the IRQ line (fast) AND the I2C status byte, so it
// does not depend on the IRQ being driven - the chip only drives it after SAMConfiguration, so the
// very first handshake must not rely on it. Waits up to timeout.
bool waitReady(uint32_t timeout) {
    const uint32_t start = millis();
    while (millis() - start < timeout) {
        if (g_irq != hal::kNoPin && digitalRead(g_irq) == LOW) return true;
        if (Wire.requestFrom(static_cast<uint16_t>(kAddr), static_cast<size_t>(1), true) == 1 &&
            (Wire.read() & 0x01)) {
            return true;
        }
        delay(1);
    }
    return false;
}

// Is a frame ready right now (non-blocking)? Checks the IRQ and the status byte.
bool ready() {
    if (g_irq != hal::kNoPin && digitalRead(g_irq) == LOW) return true;
    return Wire.requestFrom(static_cast<uint16_t>(kAddr), static_cast<size_t>(1), true) == 1 &&
           (Wire.read() & 0x01);
}

// Throw away any frame the reader is already holding. The PN532 has no reset line here, so it can keep
// a response (or a half-read frame) from before an ESP reset; a stale one would be mistaken for our
// handshake reply. Read and discard while one is pending.
void drainStale() {
    for (int i = 0; i < 4 && ready(); ++i) {
        uint8_t junk[40];
        const size_t n = Wire.requestFrom(static_cast<uint16_t>(kAddr), sizeof(junk), true);
        for (size_t k = 0; k < n; ++k) Wire.read();
    }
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

// InDataExchange (0x40) with logical target 1: send `req` to the selected tag, return the bytes after
// the status. False unless the exchange status is 0.
bool dataExchange(const uint8_t* req, uint8_t reqLen, uint8_t* out, uint8_t maxOut, uint8_t& outLen) {
    if (reqLen > 24) return false;
    uint8_t cmd[2 + 24];
    cmd[0] = 0x40;  // InDataExchange
    cmd[1] = 0x01;  // target 1
    memcpy(cmd + 2, req, reqLen);
    uint8_t resp[28];
    uint8_t rlen = 0;
    if (!command(cmd, static_cast<uint8_t>(reqLen + 2), resp, sizeof(resp), rlen, 60, 200)) return false;
    if (rlen < 2 || resp[0] != 0x41 || resp[1] != 0x00) return false;  // code 0x41, status 0
    uint8_t n = static_cast<uint8_t>(rlen - 2);
    if (n > maxOut) n = maxOut;
    memcpy(out, resp + 2, n);
    outLen = n;
    return true;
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
    g_rst = static_cast<int8_t>(hal::board().nfc.rst);
    if (!i2c::ready()) return false;
    if (g_irq != hal::kNoPin) pinMode(g_irq, INPUT_PULLUP);
    // Hard-reset the chip if RSTPDN is wired, so a begin() after emulation always starts from a clean
    // state (the PN532 has no reset of its own over I2C).
    if (g_rst != hal::kNoPin) {
        pinMode(g_rst, OUTPUT);
        digitalWrite(g_rst, LOW);
        delay(20);
        digitalWrite(g_rst, HIGH);
        delay(20);
    }

    uint8_t resp[20];
    uint8_t rlen = 0;
    const uint8_t fwCmd = 0x02;  // GetFirmwareVersion
    // Resynchronise: drain any stale frame, then retry the handshake. The first try may still consume
    // leftover bytes, so a couple of attempts make detection deterministic whatever state the unreset
    // reader was left in.
    bool got = false;
    for (int t = 0; t < 4 && !got; ++t) {
        drainStale();
        if (command(&fwCmd, 1, resp, sizeof(resp), rlen, 80, 160) && rlen >= 5 && resp[0] == 0x03) {
            got = true;
        } else {
            delay(20);
        }
    }
    if (!got) return false;  // no PN532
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

bool mifareAuth(uint8_t block, bool keyB, const uint8_t key[6], const uint8_t* uid, uint8_t uidLen) {
    uint8_t req[2 + 6 + 4];
    req[0] = keyB ? 0x61 : 0x60;  // MIFARE Authenticate with key B / key A
    req[1] = block;
    memcpy(req + 2, key, 6);
    const uint8_t n = uidLen < 4 ? uidLen : 4;  // auth takes the 4-byte UID/NUID
    memcpy(req + 8, uid, n);
    uint8_t out[4];
    uint8_t ol = 0;
    return dataExchange(req, static_cast<uint8_t>(8 + n), out, sizeof(out), ol);
}

bool read16(uint8_t addr, uint8_t out[16]) {
    const uint8_t req[2] = {0x30, addr};  // MIFARE / NTAG READ
    uint8_t len = 0;
    return dataExchange(req, sizeof(req), out, 16, len) && len == 16;
}

bool mifareWrite(uint8_t block, const uint8_t data[16]) {
    uint8_t req[2 + 16];
    req[0] = 0xA0;  // MIFARE WRITE (16 bytes)
    req[1] = block;
    memcpy(req + 2, data, 16);
    uint8_t out[4];
    uint8_t ol = 0;
    return dataExchange(req, sizeof(req), out, sizeof(out), ol);
}

bool ntagWrite(uint8_t page, const uint8_t data[4]) {
    uint8_t req[2 + 4];
    req[0] = 0xA2;  // Ultralight / NTAG WRITE (4 bytes)
    req[1] = page;
    memcpy(req + 2, data, 4);
    uint8_t out[4];
    uint8_t ol = 0;
    return dataExchange(req, sizeof(req), out, sizeof(out), ol);
}

bool pwdAuth(const uint8_t pwd[4]) {
    uint8_t req[5] = {0x1B, pwd[0], pwd[1], pwd[2], pwd[3]};  // NTAG PWD_AUTH
    uint8_t out[4];
    uint8_t ol = 0;
    return dataExchange(req, sizeof(req), out, sizeof(out), ol);  // ok (PACK returned) = correct password
}

namespace {

// Build a TgInitAsTarget command presenting `uid` (three bytes as NFCID1) as a passive ISO14443A
// target. SEL_RES 0x00 (not ISO-DEP): a reader - or a phone - completes anticollision and reads the
// UID without expecting an ISO-DEP/RATS exchange we cannot answer, which is what UID presentation
// needs. `out` must hold at least 38 bytes; returns the length written.
uint8_t buildTgInit(const uint8_t* uid, uint8_t uidLen, uint8_t out[]) {
    const uint8_t n0 = uidLen > 0 ? uid[0] : 0;
    const uint8_t n1 = uidLen > 1 ? uid[1] : 0;
    const uint8_t n2 = uidLen > 2 ? uid[2] : 0;
    const uint8_t cmd[] = {
        0x8C,              // TgInitAsTarget
        0x05,              // mode: PICC only, passive only
        0x04, 0x00,        // SENS_RES (ATQA)
        n0, n1, n2,        // NFCID1t: three UID bytes
        0x00,              // SEL_RES: no further protocol (plain NfcA, read as a UID)
        0x01, 0xFE, 0x0F, 0xBB, 0xBA, 0xA6, 0xC9, 0x89,  // FeliCa NFCID2t (unused by ISO14443A)
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // FeliCa PAD
        0xFF, 0xFF,        // system code
        0x01, 0xFE, 0x0F, 0xBB, 0xBA, 0xA6, 0xC9, 0x89, 0x00, 0x00,  // NFCID3t
        0x00,              // general-bytes length
        0x00,              // historical-bytes length
    };
    memcpy(out, cmd, sizeof(cmd));
    return static_cast<uint8_t>(sizeof(cmd));
}

}  // namespace

bool emulateUid(const uint8_t* uid, uint8_t uidLen, uint32_t timeoutMs) {
    if (!g_present) return false;
    uint8_t cmd[40];  // the TgInitAsTarget command is 38 bytes
    const uint8_t len = buildTgInit(uid, uidLen, cmd);
    if (!sendCommand(cmd, len, 60)) return false;  // ACK
    if (!waitReady(timeoutMs)) return false;        // a reader activated us within the timeout?
    uint8_t resp[40];
    uint8_t rlen = 0;
    return readResponseNow(resp, sizeof(resp), rlen) && rlen >= 1 && resp[0] == 0x8D;  // TgInitAsTarget reply
}

bool emulateStart(const uint8_t* uid, uint8_t uidLen) {
    if (!g_present) return false;
    g_listening = false;  // leave the reader/scan mode
    uint8_t cmd[40];  // the TgInitAsTarget command is 38 bytes
    const uint8_t len = buildTgInit(uid, uidLen, cmd);
    return sendCommand(cmd, len, 60);  // armed as a target; a reader activates us asynchronously
}

int emulatePoll(uint8_t* firstCmd, uint8_t maxCmd, uint8_t& firstLen) {
    firstLen = 0;
    if (!ready()) return 0;  // no reader has activated us yet
    uint8_t resp[64];
    uint8_t rlen = 0;
    if (!readResponseNow(resp, sizeof(resp), rlen)) return -1;
    if (rlen < 1 || resp[0] != 0x8D) return -1;  // 0x8D = TgInitAsTarget reply: a reader activated us
    // resp: 0x8D, Mode, then the initiator's first command (if any) - hand it back to be answered.
    if (rlen > 2 && firstCmd != nullptr) {
        uint8_t n = static_cast<uint8_t>(rlen - 2);
        if (n > maxCmd) n = maxCmd;
        memcpy(firstCmd, resp + 2, n);
        firstLen = n;
    }
    return 1;
}

// TgGetData (0x86): fetch the reader's next command while we act as a target. Waits up to timeoutMs;
// false on timeout (no reader command) or a bad status. The data is the reader's APDU/command bytes.
bool tgGetData(uint8_t* out, uint8_t maxOut, uint8_t& outLen, uint32_t timeoutMs) {
    outLen = 0;
    const uint8_t cmd = 0x86;
    uint8_t resp[64];
    uint8_t rlen = 0;
    if (!command(&cmd, 1, resp, sizeof(resp), rlen, 40, timeoutMs)) return false;
    if (rlen < 2 || resp[0] != 0x87) return false;       // code 0x87, resp[1] = status
    uint8_t n = static_cast<uint8_t>(rlen - 2);
    if (n > maxOut) n = maxOut;
    memcpy(out, resp + 2, n);
    outLen = n;
    return (resp[1] & 0x3F) == 0;                         // status 0 = a valid frame was received
}

// TgSetData (0x8E): send our response bytes to the reader. False on a bad status.
bool tgSetData(const uint8_t* data, uint8_t len) {
    if (len > 60) len = 60;
    uint8_t cmd[61];
    cmd[0] = 0x8E;
    memcpy(cmd + 1, data, len);
    uint8_t resp[8];
    uint8_t rlen = 0;
    if (!command(cmd, static_cast<uint8_t>(len + 1), resp, sizeof(resp), rlen, 40, 200)) return false;
    return rlen >= 2 && resp[0] == 0x8F && (resp[1] & 0x3F) == 0;
}

}  // namespace mantis::pn532
