// Mantis - tool "nfc": 13.56 MHz tag reader. See nfc.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "nfc.h"

#include <Arduino.h>

#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "drivers/pn532.h"
#include "hal/hal.h"

namespace mantis {

namespace nfc {

namespace {

constexpr int kMaxCards = 12;

Card g_cards[kMaxCards];
int g_count = 0;
int g_last = -1;
bool g_begun = false;
bool g_running = false;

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
        MLOGW("nfc", "no PN532 on the I2C bus");
    }
}

void start() {
    if (!g_begun || g_running) return;
    if (pn532::listen()) g_running = true;
}

void stop() { g_running = false; }

bool running() { return g_running; }

void poll() {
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

}  // namespace nfc

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdNfc(int argc, const char* const argv[], Output& out, void*) {
    if (!nfc::begun()) {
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
}

class NfcTool : public Tool {
public:
    const char* id() const override { return "nfc"; }
    const char* title() const override { return "NFC"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapNfc; }

    void begin(CommandTable& commands) override {
        nfc::begin();
        commands.add({"nfc", "[list]", "Read a 13.56 MHz tag (UID and type) with the PN532", cmdNfc, this});
    }
    void loop() override { nfc::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::NfcTool;
MANTIS_TOOL(NfcTool)
