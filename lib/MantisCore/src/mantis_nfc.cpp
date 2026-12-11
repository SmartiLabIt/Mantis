// Mantis - NFC tag identification. See mantis_nfc.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_nfc.h"

#include <cstdio>
#include <cstring>

namespace mantis::nfc {

namespace {

// The NDEF URI record's one-byte prefix abbreviations (the common ones).
const char* uriPrefix(uint8_t code) {
    switch (code) {
        case 0x01: return "http://www.";
        case 0x02: return "https://www.";
        case 0x03: return "http://";
        case 0x04: return "https://";
        case 0x05: return "tel:";
        case 0x06: return "mailto:";
        default: return "";
    }
}

// Decode the first URI/Text record of an NDEF message (the bytes after the message TLV).
bool parseMessage(const uint8_t* m, int len, char* out, size_t outSize) {
    int i = 0;
    while (i < len) {
        const uint8_t flags = m[i++];
        const bool sr = flags & 0x10;  // short record: 1-byte payload length
        const bool il = flags & 0x08;  // has an ID length
        const uint8_t tnf = flags & 0x07;
        if (i >= len) break;
        const uint8_t typeLen = m[i++];
        int payLen;
        if (sr) {
            if (i >= len) break;
            payLen = m[i++];
        } else {
            if (i + 4 > len) break;
            payLen = (m[i] << 24) | (m[i + 1] << 16) | (m[i + 2] << 8) | m[i + 3];
            i += 4;
        }
        uint8_t idLen = 0;
        if (il) {
            if (i >= len) break;
            idLen = m[i++];
        }
        if (i + typeLen > len) break;
        const uint8_t type = typeLen == 1 ? m[i] : 0;
        i += typeLen + idLen;
        if (payLen < 0 || i + payLen > len) payLen = len - i;
        const uint8_t* pay = m + i;
        if (tnf == 0x01 && type == 'U' && payLen >= 1) {  // well-known URI
            snprintf(out, outSize, "%s%.*s", uriPrefix(pay[0]), payLen - 1, pay + 1);
            return true;
        }
        if (tnf == 0x01 && type == 'T' && payLen >= 1) {  // well-known Text
            const int textOff = 1 + (pay[0] & 0x3F);     // skip the status byte and the language code
            if (textOff <= payLen) snprintf(out, outSize, "%.*s", payLen - textOff, pay + textOff);
            return true;
        }
        i += payLen;
    }
    return false;
}

}  // namespace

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

bool ndefDecode(const uint8_t* data, int len, char* out, size_t outSize) {
    if (out && outSize) out[0] = '\0';
    if (data == nullptr) return false;
    int i = 0;
    while (i < len) {
        const uint8_t t = data[i++];
        if (t == 0x00) continue;  // NULL TLV (padding)
        if (t == 0xFE) break;     // terminator TLV
        if (i >= len) break;
        int l = data[i++];
        if (l == 0xFF) {  // three-byte length form
            if (i + 2 > len) break;
            l = (data[i] << 8) | data[i + 1];
            i += 2;
        }
        if (t == 0x03) {  // the NDEF message TLV
            const int avail = i + l <= len ? l : len - i;
            return parseMessage(data + i, avail, out, outSize);
        }
        i += l;  // skip any other TLV (lock control, memory control, proprietary)
    }
    return false;
}

int ndefBuildUri(const char* uri, uint8_t* buf, int bufSize) {
    if (uri == nullptr || buf == nullptr) return 0;
    static const struct {
        uint8_t code;
        const char* p;
    } kPrefixes[] = {
        {0x02, "https://www."}, {0x01, "http://www."}, {0x04, "https://"},
        {0x03, "http://"},      {0x05, "tel:"},        {0x06, "mailto:"},
    };
    uint8_t code = 0x00;
    const char* rest = uri;
    for (const auto& pf : kPrefixes) {
        const size_t pl = strlen(pf.p);
        if (strncmp(uri, pf.p, pl) == 0) {
            code = pf.code;
            rest = uri + pl;
            break;
        }
    }
    const int restLen = static_cast<int>(strlen(rest));
    const int payLen = 1 + restLen;              // prefix code + the rest of the URI
    const int recLen = 4 + payLen;               // flags, type len, payload len, type ('U'), payload
    const int total = 2 + recLen + 1;            // TLV tag+len, record, terminator
    if (total > bufSize || payLen > 255) return 0;
    int k = 0;
    buf[k++] = 0x03;                             // NDEF message TLV
    buf[k++] = static_cast<uint8_t>(recLen);
    buf[k++] = 0xD1;                             // MB | ME | SR, TNF = well-known
    buf[k++] = 0x01;                             // type length
    buf[k++] = static_cast<uint8_t>(payLen);
    buf[k++] = 'U';
    buf[k++] = code;
    memcpy(buf + k, rest, static_cast<size_t>(restLen));
    k += restLen;
    buf[k++] = 0xFE;                             // terminator TLV
    return k;
}

int ndefBuildText(const char* text, uint8_t* buf, int bufSize) {
    if (text == nullptr || buf == nullptr) return 0;
    const int textLen = static_cast<int>(strlen(text));
    const int payLen = 3 + textLen;              // status byte, "en" language, text
    const int recLen = 4 + payLen;
    const int total = 2 + recLen + 1;
    if (total > bufSize || payLen > 255) return 0;
    int k = 0;
    buf[k++] = 0x03;
    buf[k++] = static_cast<uint8_t>(recLen);
    buf[k++] = 0xD1;                             // MB | ME | SR, TNF = well-known
    buf[k++] = 0x01;                             // type length
    buf[k++] = static_cast<uint8_t>(payLen);
    buf[k++] = 'T';
    buf[k++] = 0x02;                             // status: UTF-8, language code length 2
    buf[k++] = 'e';
    buf[k++] = 'n';
    memcpy(buf + k, text, static_cast<size_t>(textLen));
    k += textLen;
    buf[k++] = 0xFE;
    return k;
}

}  // namespace mantis::nfc
