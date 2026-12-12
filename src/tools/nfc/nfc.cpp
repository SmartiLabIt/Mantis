// Mantis - tool "nfc": 13.56 MHz tag reader. See nfc.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "nfc.h"

#include <Arduino.h>
#include <SD.h>

#include <cstring>

#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "drivers/pn532.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"

namespace mantis {

namespace nfc {

namespace {

constexpr int kMaxCards = 12;
constexpr int kDumpMax = 1024;  // MIFARE Classic 1K, or Ultralight/NTAG up to 1 KB

Card g_cards[kMaxCards];
int g_count = 0;
int g_last = -1;
bool g_begun = false;
bool g_running = false;
volatile bool g_dumping = false;  // a dump owns the reader: the background poll stands aside
bool g_emulating = false;         // presenting our UID as a target (continuous, until stopped)
bool g_emulServe = false;         // full NTAG/Ultralight emulation (answer READs from the dump)
uint8_t g_emulUid[10] = {};       // the UID being emulated, kept to re-arm after each reader read
uint8_t g_emulUidLen = 0;
int g_emulReads = 0;              // times a reader has activated us since emulateStart
uint8_t g_dump[kDumpMax];
int g_dumpLen = 0;
bool g_dumpClassic = false;  // the last dump is a 16-byte-block MIFARE Classic layout
char g_ndef[128] = "";       // decoded NDEF text/URL of the last Ultralight/NTAG dump

// Record a tag, deduped by UID. Updates g_last to the matching slot (or -1 if the table is full).
void record(const uint8_t* uid, uint8_t uidLen, uint8_t sak, uint16_t atqa) {
    for (int i = 0; i < g_count; ++i) {
        if (g_cards[i].uidLen == uidLen && memcmp(g_cards[i].uid, uid, uidLen) == 0) {
            if (g_cards[i].count < 0xFFFF) ++g_cards[i].count;
            g_last = i;
            return;
        }
    }
    if (g_count >= kMaxCards) {
        g_last = -1;
        return;
    }
    Card& c = g_cards[g_count];
    memcpy(c.uid, uid, uidLen);
    c.uidLen = uidLen;
    c.sak = sak;
    c.atqa = atqa;
    c.count = 1;
    g_last = g_count;
    ++g_count;
}

}  // namespace

void begin() {
    g_begun = pn532::begin();
    if (g_begun) {
        MLOGI("nfc", "PN532 ready (fw 0x%08lX)", static_cast<unsigned long>(pn532::firmwareVersion()));
    } else {
        MLOGW("nfc", "no PN532 on the I2C bus (will re-probe on use)");
    }
}

// The boot probe can miss (the reader may not be ready right after a reset). Re-probe on demand so the
// tool self-heals the next time its screen or command is used.
bool ensureBegun() {
    if (!g_begun) g_begun = pn532::begin();
    return g_begun;
}

void start() {
    if (!ensureBegun() || g_running) return;
    if (pn532::listen()) g_running = true;
}

void stop() { g_running = false; }

bool running() { return g_running; }

namespace {

// Answer one reader command during NTAG/Ultralight emulation, reading from g_dump. Returns the
// response length written to resp (0 to send nothing / stop). The dump holds 4 bytes per page from
// page 0, so a READ returns 16 bytes (4 pages) and FAST_READ a range.
int emulRespond(const uint8_t* cmd, uint8_t clen, uint8_t* resp, int maxResp) {
    if (clen == 0) return 0;
    const int pages = g_dumpLen / 4;
    if (pages <= 0) return 0;
    switch (cmd[0]) {
        case 0x30: {  // READ: 16 bytes = 4 pages from cmd[1], wrapping round the tag
            if (clen < 2 || maxResp < 16) return 0;
            const int start = cmd[1];
            if (start >= pages) return 0;
            for (int i = 0; i < 16; ++i) resp[i] = g_dump[((start + i / 4) % pages) * 4 + (i % 4)];
            return 16;
        }
        case 0x3A: {  // FAST_READ: pages cmd[1]..cmd[2]
            if (clen < 3) return 0;
            const int s = cmd[1], e = cmd[2];
            if (s > e || e >= pages) return 0;
            int n = 0;
            for (int p = s; p <= e && n + 4 <= maxResp; ++p)
                for (int b = 0; b < 4; ++b) resp[n++] = g_dump[p * 4 + b];
            return n;
        }
        case 0x60: {  // GET_VERSION: a plausible NTAG, storage size by dump length
            if (maxResp < 8) return 0;
            uint8_t sz = 0x0F;                       // NTAG213 (144 B)
            if (g_dumpLen > 180) sz = 0x11;          // NTAG215 (504 B)
            if (g_dumpLen > 600) sz = 0x13;          // NTAG216 (888 B)
            const uint8_t v[8] = {0x00, 0x04, 0x04, 0x02, 0x01, 0x00, sz, 0x03};
            memcpy(resp, v, 8);
            return 8;
        }
        default:
            return 0;  // HALT (0x50), PWD_AUTH, or anything we do not serve: stop answering
    }
}

// Serve a reader's read session from the dump: answer the first command, then loop until the reader
// goes quiet or a bounded number of exchanges (so this never blocks the main loop for long).
void serveNtag(const uint8_t* firstCmd, uint8_t firstLen) {
    uint8_t cmd[64];
    uint8_t clen = firstLen > sizeof(cmd) ? sizeof(cmd) : firstLen;
    memcpy(cmd, firstCmd, clen);
    for (int i = 0; i < 64; ++i) {
        uint8_t resp[60];
        const int rl = emulRespond(cmd, clen, resp, sizeof(resp));
        if (rl <= 0) break;
        if (!pn532::tgSetData(resp, static_cast<uint8_t>(rl))) break;
        if (!pn532::tgGetData(cmd, sizeof(cmd), clen, 60)) break;  // reader gone or idle
    }
}

}  // namespace

void poll() {
    if (g_dumping) return;
    if (g_emulating) {  // present our card; non-blocking, so the screen's Stop tap is never locked out
        uint8_t cmd[64];
        uint8_t clen = 0;
        const int r = pn532::emulatePoll(cmd, sizeof(cmd), clen);
        if (r != 0) {
            if (r == 1) {
                ++g_emulReads;                       // a reader activated us
                if (g_emulServe) serveNtag(cmd, clen);  // answer its READs from the dump
            }
            pn532::emulateStart(g_emulUid, g_emulUidLen);  // re-arm for the next read
        }
        return;
    }
    if (!g_running) return;
    uint8_t uid[10];
    uint8_t uidLen = 0;
    uint8_t sak = 0;
    uint16_t atqa = 0;
    const int r = pn532::poll(uid, uidLen, sak, atqa);
    if (r == 1) {
        record(uid, uidLen, sak, atqa);
        pn532::listen();  // arm the next detection
    } else if (r < 0) {
        pn532::listen();  // re-arm after a read error
    }
}

bool begun() { return g_begun; }
int count() { return g_count; }
const Card& at(int i) { return g_cards[i]; }
const Card* last() { return g_last >= 0 ? &g_cards[g_last] : nullptr; }
const uint8_t* dumpData() { return g_dump; }
int dumpLen() { return g_dumpLen; }
bool dumpIsClassic() { return g_dumpClassic; }
void dumpSetByte(int index, uint8_t value) {
    if (index >= 0 && index < g_dumpLen) g_dump[index] = value;
}

bool readOnce(Card& out, uint32_t timeoutMs) {
    uint8_t uid[10];
    uint8_t uidLen = 0;
    uint8_t sak = 0;
    uint16_t atqa = 0;
    if (!pn532::readTargetA(uid, uidLen, sak, atqa, timeoutMs)) return false;
    record(uid, uidLen, sak, atqa);
    memcpy(out.uid, uid, uidLen);
    out.uidLen = uidLen;
    out.sak = sak;
    out.atqa = atqa;
    out.count = g_last >= 0 ? g_cards[g_last].count : 1;
    return true;
}

namespace {

// Well-known MIFARE Classic keys, tried in order (the factory default first). Many access, transport
// and NDEF cards use one of these; a sector with an unknown key is left as zeros in the dump. More
// keys can be loaded from /mantis/nfc/keys.txt or typed in (see the extra-key store below).
const uint8_t kKeys[][6] = {
    {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},  // factory default
    {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5},  // MAD / public
    {0xD3, 0xF7, 0xD3, 0xF7, 0xD3, 0xF7},  // NDEF public
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0xB0, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5},
    {0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5},
    {0xD0, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5},
    {0xA0, 0xB0, 0xC0, 0xD0, 0xE0, 0xF0},
    {0xA1, 0xB1, 0xC1, 0xD1, 0xE1, 0xF1},
    {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF},
    {0x1A, 0x2B, 0x3C, 0x4D, 0x5E, 0x6F},
    {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC},
    {0x01, 0x02, 0x03, 0x04, 0x05, 0x06},
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11},
    {0x22, 0x22, 0x22, 0x22, 0x22, 0x22},
    {0x33, 0x33, 0x33, 0x33, 0x33, 0x33},
    {0x44, 0x44, 0x44, 0x44, 0x44, 0x44},
    {0x55, 0x55, 0x55, 0x55, 0x55, 0x55},
    {0x66, 0x66, 0x66, 0x66, 0x66, 0x66},
    {0x77, 0x77, 0x77, 0x77, 0x77, 0x77},
    {0x88, 0x88, 0x88, 0x88, 0x88, 0x88},
    {0x99, 0x99, 0x99, 0x99, 0x99, 0x99},
    {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA},
    {0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB},
    {0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC},
    {0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD},
    {0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE},
    {0x4D, 0x3A, 0x99, 0xC3, 0x51, 0xDD},
    {0x1A, 0x98, 0x2C, 0x7E, 0x45, 0x9A},
    {0x71, 0x4C, 0x5C, 0x88, 0x6E, 0x97},
    {0x58, 0x7E, 0xE5, 0xF9, 0x35, 0x0F},
    {0xA0, 0x47, 0x8C, 0xC3, 0x90, 0x91},
    {0x53, 0x3C, 0xB6, 0xC7, 0x23, 0xF6},
    {0x8F, 0xD0, 0xA4, 0xF2, 0x56, 0xE9},
    {0x48, 0x4F, 0x54, 0x45, 0x4C, 0x53},  // "HOTELS"
    {0x5C, 0x8F, 0xF9, 0x99, 0x0D, 0xA2},
    {0xD0, 0x1A, 0xFE, 0xEB, 0x89, 0x0A},
    {0x6A, 0x19, 0x87, 0xC4, 0x0A, 0x21},
    {0xB5, 0xFF, 0x67, 0xCB, 0xA9, 0x51},
    {0x2B, 0xA9, 0x62, 0x1E, 0x0A, 0x36},
};
constexpr int kNumKeys = static_cast<int>(sizeof(kKeys) / sizeof(kKeys[0]));

// Extra keys loaded from /mantis/nfc/keys.txt or typed in, appended to the dictionary so the dump can
// crack cards whose keys are not built in - the reliable alternative to a nested attack.
constexpr int kMaxExtraKeys = 128;
uint8_t g_extraKeys[kMaxExtraKeys][6];
int g_extraCount = 0;

int totalKeys() { return kNumKeys + g_extraCount; }
const uint8_t* keyAt(int i) { return i < kNumKeys ? kKeys[i] : g_extraKeys[i - kNumKeys]; }

void addKeyRaw(const uint8_t key[6]) {
    for (int i = 0; i < totalKeys(); ++i) {
        if (memcmp(keyAt(i), key, 6) == 0) return;  // dedup
    }
    if (g_extraCount < kMaxExtraKeys) memcpy(g_extraKeys[g_extraCount++], key, 6);
}

// Parse 12 hex digits (separators ignored) into a 6-byte key. False if there are not exactly 6 bytes.
bool parseHexKey(const char* hex, uint8_t out[6]) {
    int n = 0, nib = 0;
    uint8_t cur = 0;
    for (const char* p = hex; *p != '\0' && n < 6; ++p) {
        int v;
        if (*p >= '0' && *p <= '9') v = *p - '0';
        else if (*p >= 'A' && *p <= 'F') v = *p - 'A' + 10;
        else if (*p >= 'a' && *p <= 'f') v = *p - 'a' + 10;
        else continue;  // skip spaces, colons
        cur = static_cast<uint8_t>((cur << 4) | v);
        if (++nib == 2) {
            out[n++] = cur;
            cur = 0;
            nib = 0;
        }
    }
    return n == 6 && nib == 0;
}

// Dump a MIFARE Classic 1K, trying the key dictionary (A and B) on each sector. A key that just worked
// is tried first on the next sector (most cards reuse one key). A failed auth halts the card, so each
// attempt re-selects it. Unreadable sectors are left as zeros. readable is the authenticated bytes.
int dumpClassic(const uint8_t* uid, uint8_t uidLen, int& readable) {
    int n = 0;
    readable = 0;
    int lastKey = -1;
    bool lastB = false;
    bool gone = false;
    for (int s = 0; s < 16 && n + 64 <= kDumpMax && !gone; ++s) {  // 16 sectors of 4 blocks
        const uint8_t first = static_cast<uint8_t>(s * 4);
        int foundKey = -1;
        bool foundB = false;
        // Candidates: the last working key (cand -1), then every dictionary key as A, then as B.
        const int nk = totalKeys();
        for (int cand = -1; cand < 2 * nk && foundKey < 0; ++cand) {
            int ki;
            bool kb;
            if (cand == -1) {
                if (lastKey < 0) continue;
                ki = lastKey;
                kb = lastB;
            } else {
                ki = cand % nk;
                kb = cand >= nk;
            }
            uint8_t u[10], ul, sk;
            uint16_t aq;
            if (!pn532::readTargetA(u, ul, sk, aq, 400)) {  // re-select after the previous halt
                gone = true;
                break;
            }
            if (pn532::mifareAuth(first, kb, keyAt(ki), uid, uidLen)) {
                foundKey = ki;
                foundB = kb;
            }
        }
        if (foundKey >= 0) {
            lastKey = foundKey;
            lastB = foundB;
        }
        for (int b = 0; b < 4; ++b) {
            uint8_t blk[16] = {0};
            if (foundKey >= 0 && pn532::read16(static_cast<uint8_t>(first + b), blk)) readable += 16;
            memcpy(g_dump + n, blk, 16);
            n += 16;
        }
    }
    return n;
}

// Dump Ultralight / NTAG pages (no keys): read 16 bytes (4 pages) at a time until the tag stops
// answering (past its memory) or the buffer is full.
int dumpUltralight(int& readable) {
    int n = 0;
    readable = 0;
    for (int page = 0; n + 16 <= kDumpMax && page <= 240; page += 4) {
        uint8_t buf[16];
        if (!pn532::read16(static_cast<uint8_t>(page), buf)) break;
        memcpy(g_dump + n, buf, 16);
        n += 16;
        readable += 16;
    }
    return n;
}

}  // namespace

DumpResult dumpToSd(char* path, size_t pathSize, int& bytes, int& readable, uint32_t timeoutMs) {
    bytes = 0;
    readable = 0;
    g_dumping = true;
    uint8_t uid[10], uidLen = 0, sak = 0;
    uint16_t atqa = 0;
    if (!pn532::readTargetA(uid, uidLen, sak, atqa, timeoutMs)) {
        g_dumping = false;
        return DumpResult::NoTag;
    }
    record(uid, uidLen, sak, atqa);
    int rd = 0;
    int n = 0;
    g_dumpClassic = false;
    if (sak & 0x20) {
        n = 0;  // ISO 14443-4 smartcard: file data is protected
    } else if (sak == 0x00) {
        n = dumpUltralight(rd);  // Ultralight / NTAG
    } else {
        loadKeys();  // pull in any extra keys from /mantis/nfc/keys.txt before trying the dictionary
        n = dumpClassic(uid, uidLen, rd);  // MIFARE Classic (key dictionary)
        g_dumpClassic = true;
    }
    g_dumpLen = n;
    g_ndef[0] = '\0';
    if (!g_dumpClassic && n > 16) ndefDecode(g_dump + 16, n - 16, g_ndef, sizeof(g_ndef));
    g_dumping = false;
    if (n == 0) return DumpResult::Empty;
    if (!sdcard::mounted()) return DumpResult::NoSd;
    // Name the file by the tag's UID, in a dedicated /mantis/nfc folder.
    char uidhex[22];
    int k = 0;
    for (uint8_t i = 0; i < uidLen && k + 2 < static_cast<int>(sizeof(uidhex)); ++i) {
        k += snprintf(uidhex + k, sizeof(uidhex) - static_cast<size_t>(k), "%02X", uid[i]);
    }
    if (k == 0) snprintf(uidhex, sizeof(uidhex), "tag");
    if (!files::newPathIn("nfc", uidhex, "bin", path, pathSize)) return DumpResult::NoSd;
    File fp = SD.open(path, FILE_WRITE);
    if (!fp) return DumpResult::NoSd;
    fp.write(g_dump, static_cast<size_t>(n));
    fp.close();

    // A readable .txt report alongside the raw .bin: the identity, then a hex + ASCII table.
    char txtPath[48];
    strncpy(txtPath, path, sizeof(txtPath) - 1);
    txtPath[sizeof(txtPath) - 1] = '\0';
    if (char* dot = strrchr(txtPath, '.')) strncpy(dot, ".txt", 5);
    File tf = SD.open(txtPath, FILE_WRITE);
    if (tf) {
        char uidbuf[32];
        formatUid(uid, uidLen, uidbuf, sizeof(uidbuf));
        tf.print("Mantis NFC dump\r\n");
        tf.printf("UID:  %s\r\n", uidbuf);
        tf.printf("Type: %s\r\n", tagTypeName(sak, atqa));
        tf.printf("SAK:  0x%02X   ATQA: 0x%04X\r\n", sak, atqa);
        if (g_dumpClassic) tf.printf("Read: %d bytes, %d/16 sectors (default/known keys)\r\n", rd, rd / 64);
        else tf.printf("Read: %d bytes\r\n", n);
        if (g_ndef[0]) tf.printf("NDEF: %s\r\n", g_ndef);
        tf.print("\r\n");
        for (int off = 0; off < n; off += 16) {
            tf.printf("%03X  ", off);
            for (int b = 0; b < 16; ++b) tf.printf("%02X ", g_dump[off + b]);
            tf.print(" ");
            for (int b = 0; b < 16; ++b) {
                const uint8_t v = g_dump[off + b];
                tf.write((v >= 0x20 && v < 0x7F) ? v : '.');
            }
            tf.print("\r\n");
        }
        tf.close();
    }

    bytes = n;
    readable = rd;
    MLOGI("nfc", "dumped %d bytes (%d readable) to %s", n, rd, path);
    return DumpResult::Saved;
}

WriteResult cloneToCard(int& written, int& attempted, uint32_t timeoutMs) {
    written = 0;
    attempted = 0;
    if (g_dumpLen == 0 || !g_dumpClassic) return WriteResult::Empty;
    g_dumping = true;
    uint8_t uid[10], uidLen = 0, sak = 0;
    uint16_t atqa = 0;
    if (!pn532::readTargetA(uid, uidLen, sak, atqa, timeoutMs)) {
        g_dumping = false;
        return WriteResult::NoTag;
    }
    if ((sak & 0x20) || sak == 0x00) {  // ISO 14443-4 or Ultralight/NTAG: not a Classic target
        g_dumping = false;
        return WriteResult::NotClassic;
    }
    static const uint8_t key[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const int sectors = g_dumpLen / 64;
    bool gone = false;
    for (int s = 0; s < sectors && !gone; ++s) {
        const uint8_t first = static_cast<uint8_t>(s * 4);
        uint8_t u[10], ul, sk;
        uint16_t aq;
        if (!pn532::readTargetA(u, ul, sk, aq, 400)) {
            gone = true;
            break;
        }
        if (!pn532::mifareAuth(first, false, key, uid, uidLen)) continue;  // not a default-key sector
        for (int b = 0; b < 3; ++b) {           // data blocks only (skip the sector trailer, block 3)
            const int blk = first + b;
            if (blk == 0) continue;             // the manufacturer/UID block needs a magic card
            ++attempted;
            if (pn532::mifareWrite(static_cast<uint8_t>(blk), g_dump + blk * 16)) ++written;
        }
    }
    g_dumping = false;
    MLOGI("nfc", "cloned %d/%d blocks", written, attempted);
    return WriteResult::Done;
}

namespace {

// How many NTAG/Ultralight user pages the dump describes, from its capability container (page 3,
// byte 2 = memory size in units of 8 bytes). Falls back to "all pages after page 4" if the CC is not
// a sensible value. The config/lock pages that follow the user area are left out, so a format or a
// write never touches them.
int ntagUserPages() {
    if (g_dumpLen < 16) return 0;
    const int ccBytes = g_dump[14] * 8;      // page 3, byte 2
    int up = ccBytes / 4;
    const int haveUser = g_dumpLen / 4 - 4;  // pages we actually have after page 4
    if (up <= 0 || up > haveUser) up = haveUser;
    return up < 0 ? 0 : up;
}

// Write the dump's data blocks back onto a presented MIFARE Classic, authenticating each sector with
// the key dictionary (A then B), so it works on the original card, not only a default-key blank.
// Skips block 0 and the sector trailers. Returns the blocks written; fills attempted.
int writeClassicDump(const uint8_t* uid, uint8_t uidLen, int& attempted) {
    int written = 0;
    attempted = 0;
    const int sectors = g_dumpLen / 64;
    int lastKey = -1;
    bool lastB = false;
    bool gone = false;
    for (int s = 0; s < sectors && !gone; ++s) {
        const uint8_t first = static_cast<uint8_t>(s * 4);
        int foundKey = -1;
        bool foundB = false;
        const int nk = totalKeys();
        for (int cand = -1; cand < 2 * nk && foundKey < 0; ++cand) {
            int ki;
            bool kb;
            if (cand == -1) {
                if (lastKey < 0) continue;
                ki = lastKey;
                kb = lastB;
            } else {
                ki = cand % nk;
                kb = cand >= nk;
            }
            uint8_t u[10], ul, sk;
            uint16_t aq;
            if (!pn532::readTargetA(u, ul, sk, aq, 400)) {
                gone = true;
                break;
            }
            if (pn532::mifareAuth(first, kb, keyAt(ki), uid, uidLen)) {
                foundKey = ki;
                foundB = kb;
            }
        }
        if (foundKey < 0) continue;
        lastKey = foundKey;
        lastB = foundB;
        for (int b = 0; b < 3; ++b) {  // data blocks only (skip the trailer, block 3, and block 0)
            const int blk = first + b;
            if (blk == 0) continue;
            ++attempted;
            if (pn532::mifareWrite(static_cast<uint8_t>(blk), g_dump + blk * 16)) ++written;
        }
    }
    return written;
}

}  // namespace

WriteResult writeDumpToTag(int& written, int& attempted, uint32_t timeoutMs) {
    written = 0;
    attempted = 0;
    if (g_dumpLen == 0) return WriteResult::Empty;
    g_dumping = true;
    uint8_t uid[10], uidLen = 0, sak = 0;
    uint16_t atqa = 0;
    if (!pn532::readTargetA(uid, uidLen, sak, atqa, timeoutMs)) {
        g_dumping = false;
        return WriteResult::NoTag;
    }
    if (sak & 0x20) {  // ISO 14443-4 smartcard: not writable here
        g_dumping = false;
        return WriteResult::NotClassic;
    }
    if (sak == 0x00) {  // NTAG/Ultralight: write the user data pages from the dump
        const int last = 4 + ntagUserPages();
        for (int p = 4; p < last && p < g_dumpLen / 4; ++p) {
            ++attempted;
            if (pn532::ntagWrite(static_cast<uint8_t>(p), g_dump + p * 4)) ++written;
            else break;  // a locked page: stop
        }
    } else if (g_dumpClassic) {  // MIFARE Classic: write the data blocks with the key dictionary
        written = writeClassicDump(uid, uidLen, attempted);
    }
    g_dumping = false;
    MLOGI("nfc", "wrote %d/%d back to tag", written, attempted);
    return WriteResult::Done;
}

WriteResult formatTag(int& pages, uint32_t timeoutMs) {
    pages = 0;
    g_dumping = true;
    uint8_t uid[10], uidLen = 0, sak = 0;
    uint16_t atqa = 0;
    if (!pn532::readTargetA(uid, uidLen, sak, atqa, timeoutMs)) {
        g_dumping = false;
        return WriteResult::NoTag;
    }
    if (sak != 0x00) {  // only NTAG / Ultralight are formatted here (no keys)
        g_dumping = false;
        return WriteResult::NotClassic;
    }
    // An empty NDEF TLV at page 4 (03 00 FE 00), then zero the rest of the user area. The user-page
    // count comes from the tag's own CC (read page 3), so the lock/config pages are never written.
    uint8_t cc[16];
    int userPages = 36;  // NTAG213 default if the CC cannot be read
    if (pn532::read16(0, cc)) {
        const int ccBytes = cc[14] * 8;  // page 3, byte 2
        if (ccBytes > 0 && ccBytes <= 888) userPages = ccBytes / 4;
    }
    static const uint8_t empty[4] = {0x03, 0x00, 0xFE, 0x00};
    if (!pn532::ntagWrite(4, empty)) {
        g_dumping = false;
        return WriteResult::Done;  // could not write even the first page
    }
    ++pages;
    static const uint8_t zero[4] = {0, 0, 0, 0};
    for (int p = 5; p < 4 + userPages; ++p) {
        if (!pn532::ntagWrite(static_cast<uint8_t>(p), zero)) break;
        ++pages;
    }
    g_dumping = false;
    MLOGI("nfc", "formatted %d pages", pages);
    return WriteResult::Done;
}

namespace {

// The NTAG config page base (CFG0) of the presented tag, from its CC (page 3, byte 2), or 0 if it is
// not a recognised NTAG. PWD is at CFG0+2, PACK at CFG0+3.
int ntagCfg0() {
    uint8_t cc[16];
    if (!pn532::read16(0, cc)) return 0;
    switch (cc[14]) {  // page 3, byte 2
        case 0x12: return 0x29;  // NTAG213
        case 0x3E: return 0x83;  // NTAG215
        case 0x6D: return 0xE3;  // NTAG216
        default: return 0;
    }
}

}  // namespace

WriteResult setNtagPassword(const uint8_t pwd[4], uint32_t timeoutMs) {
    g_dumping = true;
    uint8_t uid[10], uidLen = 0, sak = 0;
    uint16_t atqa = 0;
    if (!pn532::readTargetA(uid, uidLen, sak, atqa, timeoutMs)) {
        g_dumping = false;
        return WriteResult::NoTag;
    }
    const int cfg0 = (sak == 0x00) ? ntagCfg0() : 0;
    if (cfg0 == 0) {
        g_dumping = false;
        return WriteResult::NotClassic;  // only recognised NTAGs have a password
    }
    uint8_t cfg[16];
    if (!pn532::read16(static_cast<uint8_t>(cfg0), cfg)) {  // CFG0, CFG1, PWD, PACK
        g_dumping = false;
        return WriteResult::Empty;  // already protected and we have no password: cannot read config
    }
    const uint8_t pack[4] = {0, 0, 0, 0};
    const uint8_t c0[4] = {cfg[0], cfg[1], cfg[2], 0x04};                       // AUTH0 = page 4
    const uint8_t c1[4] = {static_cast<uint8_t>(cfg[4] | 0x80), cfg[5], cfg[6], cfg[7]};  // PROT = r+w
    bool ok = pn532::ntagWrite(static_cast<uint8_t>(cfg0 + 2), pwd);            // PWD
    ok = pn532::ntagWrite(static_cast<uint8_t>(cfg0 + 3), pack) && ok;          // PACK
    ok = pn532::ntagWrite(static_cast<uint8_t>(cfg0), c0) && ok;                // CFG0
    ok = pn532::ntagWrite(static_cast<uint8_t>(cfg0 + 1), c1) && ok;            // CFG1
    g_dumping = false;
    MLOGI("nfc", "set NTAG password (%s)", ok ? "ok" : "partial");
    return ok ? WriteResult::Done : WriteResult::Empty;
}

WriteResult removeNtagPassword(const uint8_t pwd[4], uint32_t timeoutMs) {
    g_dumping = true;
    uint8_t uid[10], uidLen = 0, sak = 0;
    uint16_t atqa = 0;
    if (!pn532::readTargetA(uid, uidLen, sak, atqa, timeoutMs)) {
        g_dumping = false;
        return WriteResult::NoTag;
    }
    const int cfg0 = (sak == 0x00) ? ntagCfg0() : 0;
    if (cfg0 == 0) {
        g_dumping = false;
        return WriteResult::NotClassic;
    }
    pn532::pwdAuth(pwd);  // authenticate if the tag is protected (harmless if it is not)
    uint8_t cfg[16];
    if (!pn532::read16(static_cast<uint8_t>(cfg0), cfg)) {  // wrong password -> cannot read the config
        g_dumping = false;
        return WriteResult::Empty;
    }
    const uint8_t c0[4] = {cfg[0], cfg[1], cfg[2], 0xFF};                        // AUTH0 = 0xFF: no pages
    const uint8_t c1[4] = {static_cast<uint8_t>(cfg[4] & 0x7F), cfg[5], cfg[6], cfg[7]};  // PROT off
    bool ok = pn532::ntagWrite(static_cast<uint8_t>(cfg0), c0);
    ok = pn532::ntagWrite(static_cast<uint8_t>(cfg0 + 1), c1) && ok;
    g_dumping = false;
    MLOGI("nfc", "removed NTAG password (%s)", ok ? "ok" : "failed");
    return ok ? WriteResult::Done : WriteResult::Empty;
}

bool loadDump(const char* path, int& bytes) {
    bytes = 0;
    if (!sdcard::mounted()) return false;
    File fp = SD.open(path, FILE_READ);
    if (!fp) return false;
    int n = static_cast<int>(fp.read(g_dump, sizeof(g_dump)));
    fp.close();
    if (n <= 0) return false;
    g_dumpLen = n;
    g_dumpClassic = (n == 1024);  // a Classic 1K dump is exactly 16 sectors x 64 bytes
    g_ndef[0] = '\0';
    if (!g_dumpClassic && n > 16) ndefDecode(g_dump + 16, n - 16, g_ndef, sizeof(g_ndef));
    bytes = n;
    MLOGI("nfc", "loaded %d bytes from %s", n, path);
    return true;
}

bool addKey(const char* hex) {
    uint8_t k[6];
    if (!parseHexKey(hex, k)) return false;
    addKeyRaw(k);
    return true;
}

int loadKeys() {
    if (!sdcard::mounted()) return 0;
    File f = SD.open("/mantis/nfc/keys.txt", FILE_READ);
    if (!f) return 0;
    int added = 0;
    char line[48];
    int li = 0;
    auto flush = [&]() {
        line[li] = '\0';
        if (li > 0) {
            uint8_t k[6];
            const int before = g_extraCount;
            if (parseHexKey(line, k)) {
                addKeyRaw(k);
                if (g_extraCount > before) ++added;
            }
        }
        li = 0;
    };
    while (f.available()) {
        const char c = static_cast<char>(f.read());
        if (c == '\n' || c == '\r') flush();
        else if (li < static_cast<int>(sizeof(line)) - 1) line[li++] = c;
    }
    flush();  // last line without a newline
    f.close();
    if (added > 0) MLOGI("nfc", "loaded %d keys from keys.txt", added);
    return added;
}

int keyCount() { return totalKeys(); }

const char* lastNdef() { return g_ndef; }

bool readNdef(char* out, size_t size, uint32_t timeoutMs) {
    if (out && size) out[0] = '\0';
    g_dumping = true;
    uint8_t uid[10], uidLen = 0, sak = 0;
    uint16_t atqa = 0;
    if (!pn532::readTargetA(uid, uidLen, sak, atqa, timeoutMs)) {
        g_dumping = false;
        return false;
    }
    bool ok = false;
    if (sak == 0x00) {  // NDEF lives on an Ultralight / NTAG
        int rd = 0;
        const int n = dumpUltralight(rd);  // g_dump now holds the pages
        g_dumpLen = n;
        g_dumpClassic = false;
        ok = n > 16 && ndefDecode(g_dump + 16, n - 16, g_ndef, sizeof(g_ndef));
    }
    g_dumping = false;
    if (out && size) snprintf(out, size, "%s", g_ndef);
    return ok;
}

// Write a built NDEF message to a presented NTAG, 4 bytes per page from page 4.
WriteResult writeNdef(const uint8_t* ndef, int len, uint32_t timeoutMs) {
    g_dumping = true;
    uint8_t uid[10], uidLen = 0, sak = 0;
    uint16_t atqa = 0;
    if (!pn532::readTargetA(uid, uidLen, sak, atqa, timeoutMs)) {
        g_dumping = false;
        return WriteResult::NoTag;
    }
    if (sak != 0x00) {  // NDEF write targets an Ultralight / NTAG
        g_dumping = false;
        return WriteResult::NotClassic;
    }
    int written = 0;
    for (int off = 0; off < len; off += 4) {
        uint8_t page[4] = {0, 0, 0, 0};
        for (int b = 0; b < 4 && off + b < len; ++b) page[b] = ndef[off + b];
        if (!pn532::ntagWrite(static_cast<uint8_t>(4 + off / 4), page)) break;
        written += 4;
    }
    g_dumping = false;
    return written > 0 ? WriteResult::Done : WriteResult::NotClassic;
}

WriteResult writeNdefUri(const char* uri, uint32_t timeoutMs) {
    uint8_t ndef[128];
    const int len = ndefBuildUri(uri, ndef, sizeof(ndef));
    if (len == 0) return WriteResult::Empty;
    return writeNdef(ndef, len, timeoutMs);
}

WriteResult writeNdefText(const char* text, uint32_t timeoutMs) {
    uint8_t ndef[128];
    const int len = ndefBuildText(text, ndef, sizeof(ndef));
    if (len == 0) return WriteResult::Empty;
    return writeNdef(ndef, len, timeoutMs);
}

bool emulate(uint32_t timeoutMs) {
    const Card* c = last();
    if (c == nullptr) return false;
    g_dumping = true;
    const bool ok = pn532::emulateUid(c->uid, c->uidLen, timeoutMs);
    pn532::begin();  // leave target mode so tag reading works again
    g_dumping = false;
    if (g_running) pn532::listen();  // re-arm the background scan the screen started
    return ok;
}

bool emulateStart() {
    // If the current dump is an NTAG/Ultralight, emulate it in full (a reader reads its content),
    // taking the UID from the dump's first pages. Otherwise present just the last tag's UID.
    if (!g_dumpClassic && g_dumpLen >= 8) {
        g_emulServe = true;
        g_emulUid[0] = g_dump[0];
        g_emulUid[1] = g_dump[1];
        g_emulUid[2] = g_dump[2];
        g_emulUidLen = 3;
    } else {
        const Card* c = last();
        if (c == nullptr) return false;
        g_emulServe = false;
        memcpy(g_emulUid, c->uid, c->uidLen);
        g_emulUidLen = c->uidLen;
    }
    g_emulReads = 0;
    if (!pn532::emulateStart(g_emulUid, g_emulUidLen)) return false;
    g_running = false;   // stop the read scan while we present as a target
    g_emulating = true;
    return true;
}

void emulateStop() {
    if (!g_emulating) return;
    g_emulating = false;
    pn532::begin();                        // leave target mode
    if (pn532::listen()) g_running = true;  // resume the background scan
}

bool emulating() { return g_emulating; }
bool emulateFull() { return g_emulServe; }
int emulateReads() { return g_emulReads; }

bool recognize(const uint8_t* uid, uint8_t uidLen, char* name, size_t nameSize) {
    if (name && nameSize) name[0] = '\0';
    if (!sdcard::mounted()) return false;
    char uidhex[22];
    int k = 0;
    for (uint8_t i = 0; i < uidLen && k + 2 < static_cast<int>(sizeof(uidhex)); ++i) {
        k += snprintf(uidhex + k, sizeof(uidhex) - static_cast<size_t>(k), "%02X", uid[i]);
    }
    if (k == 0) return false;
    File d = SD.open("/mantis/nfc");
    if (!d || !d.isDirectory()) {
        if (d) d.close();
        return false;
    }
    bool found = false;
    for (File f = d.openNextFile(); f && !found; f = d.openNextFile()) {
        const char* fn = f.name();
        const char* slash = strrchr(fn, '/');
        const char* base = slash ? slash + 1 : fn;  // the SD core may give a path or a basename
        if (strncmp(base, uidhex, static_cast<size_t>(k)) == 0 && strstr(base, ".bin")) {
            if (name && nameSize) snprintf(name, nameSize, "%s", base);
            found = true;
        }
        f.close();
    }
    d.close();
    return found;
}

}  // namespace nfc

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdNfc(int argc, const char* const argv[], Output& out, void*) {
    if (!nfc::ensureBegun()) {
        out.println("  no PN532 on the I2C bus (check the DIP switches = I2C, and 3.3 V)");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "list")) {
        out.printf("  %d tag%s seen:\r\n", nfc::count(), nfc::count() == 1 ? "" : "s");
        for (int i = 0; i < nfc::count(); ++i) {
            const nfc::Card& c = nfc::at(i);
            char uidbuf[32];
            nfc::formatUid(c.uid, c.uidLen, uidbuf, sizeof(uidbuf));
            out.printf("   %s  %s  (x%u)\r\n", uidbuf, nfc::tagTypeName(c.sak, c.atqa), c.count);
        }
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "dump")) {
        out.println("  hold a tag on the reader to dump it to SD (4 s)...");
        char path[48];
        int bytes = 0, readable = 0;
        switch (nfc::dumpToSd(path, sizeof(path), bytes, readable, 4000)) {
            case nfc::DumpResult::NoTag: out.println("  no tag"); break;
            case nfc::DumpResult::Empty: out.println("  nothing to dump (a protected ISO 14443-4 card?)"); break;
            case nfc::DumpResult::NoSd: out.println("  no SD card mounted"); break;
            case nfc::DumpResult::Saved:
                out.printf("  saved %d bytes (%d readable, %d/16 sectors) to %s\r\n", bytes, readable,
                           readable / 64, path);
                break;
        }
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "clone")) {
        out.println("  present a BLANK or magic MIFARE Classic to write the last dump (4 s)...");
        int w = 0, a = 0;
        switch (nfc::cloneToCard(w, a, 4000)) {
            case nfc::WriteResult::NoTag: out.println("  no tag"); break;
            case nfc::WriteResult::Empty: out.println("  no MIFARE Classic dump in memory - dump one first"); break;
            case nfc::WriteResult::NotClassic: out.println("  not a MIFARE Classic (present a blank/magic Classic)"); break;
            case nfc::WriteResult::Done:
                out.printf("  wrote %d/%d data blocks (sectors with the default key)\r\n", w, a);
                break;
        }
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "write")) {
        out.println("  present a tag to write the current dump back onto it (4 s)...");
        int w = 0, a = 0;
        switch (nfc::writeDumpToTag(w, a, 4000)) {
            case nfc::WriteResult::NoTag: out.println("  no tag"); break;
            case nfc::WriteResult::Empty: out.println("  no dump in memory - dump or load one first"); break;
            case nfc::WriteResult::NotClassic: out.println("  this tag type cannot be written (an ISO 14443-4 card)"); break;
            case nfc::WriteResult::Done: out.printf("  wrote %d/%d blocks/pages\r\n", w, a); break;
        }
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "format")) {
        out.println("  present an NTAG/Ultralight to erase it to an empty NDEF (4 s)...");
        int p = 0;
        switch (nfc::formatTag(p, 4000)) {
            case nfc::WriteResult::NoTag: out.println("  no tag"); break;
            case nfc::WriteResult::NotClassic: out.println("  only NTAG/Ultralight can be formatted here"); break;
            case nfc::WriteResult::Empty: out.println("  nothing to do"); break;
            case nfc::WriteResult::Done: out.printf("  formatted %d pages\r\n", p); break;
        }
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "key")) {
        if (argc < 3) {
            out.printf("  %d keys in the dictionary. Usage: nfc key <12 hex>\r\n", nfc::keyCount());
            return;
        }
        if (nfc::addKey(argv[2])) out.printf("  key added (%d in the dictionary now)\r\n", nfc::keyCount());
        else out.println("  not a 6-byte key (need 12 hex digits)");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "keys")) {
        const int added = nfc::loadKeys();
        out.printf("  %d keys total (%d loaded from /mantis/nfc/keys.txt)\r\n", nfc::keyCount(), added);
        return;
    }
    if (argc >= 3 && (equalsIgnoreCase(argv[1], "setpwd") || equalsIgnoreCase(argv[1], "rmpwd"))) {
        unsigned b0, b1, b2, b3;
        if (sscanf(argv[2], "%2x%2x%2x%2x", &b0, &b1, &b2, &b3) != 4) {
            out.println("  password is 8 hex digits (4 bytes)");
            return;
        }
        const uint8_t pwd[4] = {static_cast<uint8_t>(b0), static_cast<uint8_t>(b1),
                                static_cast<uint8_t>(b2), static_cast<uint8_t>(b3)};
        const bool set = equalsIgnoreCase(argv[1], "setpwd");
        out.printf("  present an NTAG to %s its password (4 s)...\r\n", set ? "set" : "remove");
        const nfc::WriteResult r = set ? nfc::setNtagPassword(pwd, 4000) : nfc::removeNtagPassword(pwd, 4000);
        switch (r) {
            case nfc::WriteResult::Done: out.printf("  %s\r\n", set ? "password set" : "password removed"); break;
            case nfc::WriteResult::NoTag: out.println("  no tag"); break;
            case nfc::WriteResult::NotClassic: out.println("  not a password-capable NTAG"); break;
            case nfc::WriteResult::Empty: out.println("  refused (wrong password or already protected)"); break;
        }
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "ndef")) {
        out.println("  present an NTAG to read its NDEF (4 s)...");
        char text[128];
        if (nfc::readNdef(text, sizeof(text), 4000)) out.printf("  NDEF: %s\r\n", text);
        else out.println("  no NDEF record (or not an NTAG/Ultralight)");
        return;
    }
    if (argc >= 3 && (equalsIgnoreCase(argv[1], "url") || equalsIgnoreCase(argv[1], "text"))) {
        const bool url = equalsIgnoreCase(argv[1], "url");
        char text[96];
        int k = 0;
        for (int i = 2; i < argc && k < static_cast<int>(sizeof(text)) - 1; ++i) {  // join the words
            if (i > 2) text[k++] = ' ';
            for (const char* p = argv[i]; *p && k < static_cast<int>(sizeof(text)) - 1; ++p) text[k++] = *p;
        }
        text[k] = '\0';
        out.printf("  present an NTAG to write the %s...\r\n", url ? "URL" : "text");
        const nfc::WriteResult r = url ? nfc::writeNdefUri(text, 4000) : nfc::writeNdefText(text, 4000);
        switch (r) {
            case nfc::WriteResult::Done: out.printf("  wrote %s\r\n", text); break;
            case nfc::WriteResult::NoTag: out.println("  no tag"); break;
            case nfc::WriteResult::NotClassic: out.println("  present an NTAG/Ultralight (NDEF is not for Classic)"); break;
            case nfc::WriteResult::Empty: out.println("  too long for this tag"); break;
        }
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "emulate")) {
        if (nfc::last() == nullptr) {
            out.println("  read a tag first - its UID is what gets emulated");
            return;
        }
        out.println("  emulating the last UID - hold the device to a reader (6 s)...");
        out.println(nfc::emulate(6000) ? "  a reader activated us" : "  no reader (timed out)");
        return;
    }
    out.println("  present a tag to the reader (4 s)...");
    nfc::Card c;
    if (!nfc::readOnce(c, 4000)) {
        out.println("  no tag");
        return;
    }
    char uidbuf[32];
    nfc::formatUid(c.uid, c.uidLen, uidbuf, sizeof(uidbuf));
    out.printf("  UID   %s  (%u bytes)\r\n", uidbuf, c.uidLen);
    out.printf("  type  %s\r\n", nfc::tagTypeName(c.sak, c.atqa));
    out.printf("  SAK 0x%02X  ATQA 0x%04X\r\n", c.sak, c.atqa);
    char known[40];
    if (nfc::recognize(c.uid, c.uidLen, known, sizeof(known))) out.printf("  known: dumped before (%s)\r\n", known);
}

class NfcTool : public Tool {
public:
    const char* id() const override { return "nfc"; }
    const char* title() const override { return "NFC"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapNfc; }

    void begin(CommandTable& commands) override {
        nfc::begin();
        commands.add({"nfc", "[dump|clone|write|format|key|keys|setpwd|rmpwd|ndef|url|text|emulate]",
                      "Read / write / clone / keys / password / NDEF / emulate a tag (PN532)", cmdNfc, this});
    }
    void loop() override { nfc::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::NfcTool;
MANTIS_TOOL(NfcTool)
