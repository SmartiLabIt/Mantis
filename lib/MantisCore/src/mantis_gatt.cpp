// Mantis - GATT explorer helpers. See mantis_gatt.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_gatt.h"

#include <cctype>
#include <cstring>

namespace mantis::gatt {

namespace {

int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// Parse exactly four hex digits at `s` into a 16-bit value; -1 on any non-hex.
int parse4(const char* s) {
    int v = 0;
    for (int i = 0; i < 4; ++i) {
        const int h = hexVal(s[i]);
        if (h < 0) return -1;
        v = (v << 4) | h;
    }
    return v;
}

constexpr char kBaseSuffix[] = "-0000-1000-8000-00805f9b34fb";

}  // namespace

uint16_t shortUuid(const char* uuid) {
    if (uuid == nullptr) return 0;
    const size_t n = strlen(uuid);
    if (n == 4) {
        const int v = parse4(uuid);
        return v < 0 ? 0 : static_cast<uint16_t>(v);
    }
    if (n == 36 && uuid[0] == '0' && uuid[1] == '0' && uuid[2] == '0' && uuid[3] == '0') {
        // Must be the Bluetooth base UUID, so only the 16-bit part varies.
        for (size_t i = 0; kBaseSuffix[i] != '\0'; ++i) {
            if (tolower(static_cast<unsigned char>(uuid[8 + i])) != kBaseSuffix[i]) return 0;
        }
        const int v = parse4(uuid + 4);
        return v < 0 ? 0 : static_cast<uint16_t>(v);
    }
    return 0;
}

const char* uuidName(uint16_t u) {
    switch (u) {
        // Services
        case 0x1800: return "Generic Access";
        case 0x1801: return "Generic Attribute";
        case 0x1802: return "Immediate Alert";
        case 0x1803: return "Link Loss";
        case 0x1804: return "Tx Power";
        case 0x180A: return "Device Information";
        case 0x180D: return "Heart Rate";
        case 0x180F: return "Battery";
        case 0x1811: return "Alert Notification";
        case 0x1812: return "HID";
        case 0x1819: return "Location and Navigation";
        case 0x181A: return "Environmental Sensing";
        case 0x1826: return "Fitness Machine";
        // Characteristics
        case 0x2A00: return "Device Name";
        case 0x2A01: return "Appearance";
        case 0x2A19: return "Battery Level";
        case 0x2A23: return "System ID";
        case 0x2A24: return "Model Number";
        case 0x2A25: return "Serial Number";
        case 0x2A26: return "Firmware Revision";
        case 0x2A27: return "Hardware Revision";
        case 0x2A28: return "Software Revision";
        case 0x2A29: return "Manufacturer";
        case 0x2A37: return "Heart Rate Measurement";
        case 0x2A6E: return "Temperature";
        case 0x2A6F: return "Humidity";
        default: return "";
    }
}

void propsText(uint8_t props, char* buf, size_t size) {
    if (buf == nullptr || size == 0) return;
    buf[0] = '\0';
    size_t o = 0;
    auto add = [&](const char* s) {
        while (o > 0 && o < size - 1 && s[0] != '\0') {  // separator before the next token
            buf[o++] = ' ';
            break;
        }
        for (const char* p = s; *p != '\0' && o < size - 1; ++p) buf[o++] = *p;
        buf[o] = '\0';
    };
    if (props & PropRead) add("R");
    if (props & PropWrite) add("W");
    if (props & PropWriteNR) add("Wnr");
    if (props & PropNotify) add("N");
    if (props & PropIndicate) add("I");
    if (props & PropBroadcast) add("B");
}

}  // namespace mantis::gatt
