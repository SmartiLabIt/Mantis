// Mantis - NFC tag identification. See mantis_nfc.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_nfc.h"

#include <cstdio>

namespace mantis::nfc {

const char* tagTypeName(uint8_t sak, uint16_t atqa) {
    // Bit 5 of SAK set: the card is ISO 14443-4 compliant (a smartcard: DESFire, EMV bank card, an
    // e-passport, JCOP). Their file data is protected, so only the UID is readable without keys.
    if (sak & 0x20) return "ISO 14443-4 (DESFire / bank / passport)";
    switch (sak) {
        case 0x08: return "MIFARE Classic 1K";
        case 0x18: return "MIFARE Classic 4K";
        case 0x09: return "MIFARE Mini";
        case 0x10: return "MIFARE Plus 2K (SL2)";
        case 0x11: return "MIFARE Plus 4K (SL2)";
        case 0x00:
            // SAK 0 is MIFARE Ultralight or an NTAG; ATQA 0x0044 is the usual Ultralight/NTAG answer.
            return atqa == 0x0044 ? "MIFARE Ultralight / NTAG" : "MIFARE Ultralight";
        default: return "ISO 14443A tag";
    }
}

void formatUid(const uint8_t* uid, uint8_t len, char* buf, size_t size) {
    if (buf == nullptr || size == 0) return;
    if (len > 10) len = 10;
    size_t used = 0;
    for (uint8_t i = 0; i < len && used + 3 < size; ++i) {
        used += static_cast<size_t>(snprintf(buf + used, size - used, i ? ":%02X" : "%02X", uid[i]));
    }
    if (len == 0) snprintf(buf, size, "(none)");
}

}  // namespace mantis::nfc
