// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "i2c.h"

#include <Arduino.h>
#include <Wire.h>

#include "hal/hal.h"

namespace mantis::i2c {

namespace {

constexpr uint32_t kClockHz = 100000;  // standard mode: safe with long wires and several pull-ups
bool g_ready = false;

}  // namespace

bool begin() {
    const hal::I2cPins& p = hal::board().i2c;
    if (p.sda == hal::kNoPin || p.scl == hal::kNoPin) return false;
    g_ready = Wire.begin(p.sda, p.scl, kClockHz);
    if (g_ready) Wire.setTimeOut(20);
    return g_ready;
}

bool ready() { return g_ready; }

bool linesIdle() {
    if (!g_ready) return false;
    const hal::I2cPins& p = hal::board().i2c;
    for (int i = 0; i < 3; ++i) {  // a transfer in progress can pull a line low for a moment
        if (digitalRead(p.sda) == HIGH && digitalRead(p.scl) == HIGH) return true;
        delayMicroseconds(200);
    }
    return false;
}

bool present(uint8_t address) {
    if (!g_ready) return false;
    Wire.beginTransmission(address);
    return Wire.endTransmission() == 0;
}

int scan(uint8_t* found, int max) {
    int n = 0;
    for (uint8_t a = 0x08; a <= 0x77 && n < max; ++a) {
        if (present(a)) found[n++] = a;
    }
    return n;
}

const char* knownDevice(uint8_t address) {
    switch (address) {
        case 0x3C: case 0x3D: return "OLED display (SSD1306)";
        case 0x40: return "INA219 current sensor, or HTU21D / SHT2x";
        case 0x44: case 0x45: return "SHT3x temperature and humidity";
        case 0x48: return "ADS1115 ADC, or LM75 temperature";
        case 0x50: case 0x51: case 0x52: case 0x53:
        case 0x54: case 0x55: case 0x56: case 0x57: return "EEPROM (AT24Cxx)";
        case 0x24: return "PN532 NFC reader";
        case 0x68: return "DS3231 real-time clock (or MPU-6050)";
        case 0x76: case 0x77: return "BME280 / BMP280 pressure sensor";
        default: return "";
    }
}

bool read(uint8_t address, uint8_t reg, uint8_t* data, size_t len) {
    if (!g_ready) return false;
    Wire.beginTransmission(address);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(static_cast<uint16_t>(address), len, true) != len) return false;
    for (size_t i = 0; i < len; ++i) data[i] = static_cast<uint8_t>(Wire.read());
    return true;
}

bool write(uint8_t address, uint8_t reg, const uint8_t* data, size_t len) {
    if (!g_ready) return false;
    Wire.beginTransmission(address);
    Wire.write(reg);
    Wire.write(data, len);
    return Wire.endTransmission() == 0;
}

}  // namespace mantis::i2c
