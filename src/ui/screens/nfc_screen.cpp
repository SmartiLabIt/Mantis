// Mantis - screen "NFC": read a 13.56 MHz tag with the PN532, dump it to SD, and view the dump.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/worker.h"
#include "hal/hal.h"
#include "tools/nfc/nfc.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kMessageMs = 6000;
constexpr int kCols = 6;   // bytes per hex row (6 so hex and the ASCII gutter do not overlap at 240px)
constexpr int kRows = 13;  // hex rows per page
constexpr int kPage = kCols * kRows;

// The dump runs on the worker task (it reads every block and writes the SD card, which blocks).
char g_dumpPath[48] = "";
int g_dumpBytes = 0;
int g_dumpReadable = 0;
nfc::DumpResult g_dumpResult = nfc::DumpResult::NoTag;
void dumpJob() {
    g_dumpResult = nfc::dumpToSd(g_dumpPath, sizeof(g_dumpPath), g_dumpBytes, g_dumpReadable, 4000);
}

int g_cloneWritten = 0;
int g_cloneAttempted = 0;
nfc::WriteResult g_cloneResult = nfc::WriteResult::NoTag;
void cloneJob() { g_cloneResult = nfc::cloneToCard(g_cloneWritten, g_cloneAttempted, 4000); }

bool g_emulResult = false;
void emulJob() { g_emulResult = nfc::emulate(6000); }

class NfcScreen : public Screen {
public:
    const char* title() const override { return "NFC"; }
    const char* subtitle() const override { return "Read / copy / view 13.56 MHz tags (PN532)"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return ""; }  // flat list with the other modules
    const char* icon() const override { return "device"; }
    uint32_t requiredCaps() const override { return hal::CapNfc; }
    uint16_t order() const override { return 120; }

    void enter() override {
        messageAt_ = 0;
        dumping_ = false;
        viewing_ = false;
        offset_ = 0;
        nfc::start();
    }
    void leave() override { nfc::stop(); }

    bool update() override {
        if (dumping_ || cloning_ || emulating_) {
            if (worker::consumeDone()) {
                const bool wasClone = cloning_;
                const bool wasEmul = emulating_;
                dumping_ = false;
                cloning_ = false;
                emulating_ = false;
                if (wasEmul) buildEmulMessage();
                else if (wasClone) buildCloneMessage();
                else buildMessage();
                messageAt_ = millis();
            }
            return true;
        }
        if (viewing_) return false;  // static view; redraws on tap
        const uint32_t now = millis();
        if (now - lastDraw_ < 250) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        list_.place(a);
        if (!nfc::begun()) {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("NFC reader", a.x + 12, a.y + 8);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kError);
            draw::wrapped(g, "No PN532 on the I2C bus. Check the module's DIP switches are set to I2C.",
                          a.x + 12, static_cast<int16_t>(a.y + 40), static_cast<int16_t>(a.w - 24), 18);
            return;
        }
        if (dumping_ || cloning_ || emulating_) {
            draw::spinner(g, a.x + a.w / 2, a.y + a.h / 2 - 18, 14, theme::kAccent);
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            const char* l = emulating_ ? "Emulating..." : cloning_ ? "Writing to card..." : "Dumping to SD...";
            g.drawString(l, a.x + a.w / 2, a.y + a.h / 2 + 20);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            const char* s =
                emulating_ ? "hold near a reader" : cloning_ ? "hold the blank card still" : "hold the tag still";
            g.drawString(s, a.x + a.w / 2, a.y + a.h / 2 + 42);
            return;
        }
        if (viewing_) drawView(g, a);
        else drawInfo(g, a);
    }

    bool tap(int16_t x, int16_t y, const Rect& a) override {
        list_.place(a);
        if (viewing_) {
            if (list_.button(0, 3).contains(x, y)) {
                if (offset_ == 0) return false;
                offset_ = offset_ >= kPage ? offset_ - kPage : 0;
                return true;
            }
            if (list_.button(1, 3).contains(x, y)) {
                if (offset_ + kPage >= nfc::dumpLen()) return false;
                offset_ += kPage;
                return true;
            }
            if (list_.button(2, 3).contains(x, y)) {
                viewing_ = false;
                return true;
            }
            return false;
        }
        if (list_.button(0, 4).contains(x, y)) {  // Dump
            if (worker::start(&dumpJob)) dumping_ = true;
            return true;
        }
        if (list_.button(1, 4).contains(x, y) && nfc::dumpLen() > 0) {  // View the last dump
            viewing_ = true;
            offset_ = 0;
            return true;
        }
        if (list_.button(2, 4).contains(x, y) && nfc::dumpLen() > 0 && nfc::dumpIsClassic()) {  // Write/clone
            if (worker::start(&cloneJob)) cloning_ = true;
            return true;
        }
        if (list_.button(3, 4).contains(x, y) && nfc::last() != nullptr) {  // Emulate the last UID
            if (worker::start(&emulJob)) emulating_ = true;
            return true;
        }
        return false;
    }

private:
    void drawInfo(Gfx& g, const Rect& a) {
        const int16_t x = static_cast<int16_t>(a.x + 12);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("NFC reader", x, static_cast<int16_t>(a.y + 8));

        if (messageAt_ != 0 && millis() - messageAt_ < kMessageMs) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kAccent);
            draw::wrapped(g, message_, x, static_cast<int16_t>(a.y + 34),
                          static_cast<int16_t>(a.w - 2 * x), 18);
        } else {
            const nfc::Card* c = nfc::last();
            if (c == nullptr) {
                g.setFont(theme::kFontText);
                g.setTextColor(theme::kTextDim);
                g.setTextDatum(lgfx::textdatum_t::middle_center);
                g.drawString("Present a tag", a.x + a.w / 2, a.y + a.h / 2 - 20);
            } else {
                drawCard(g, a, x, *c);
            }
        }
        draw::button(g, list_.button(0, 4), "Dump");
        draw::button(g, list_.button(1, 4), "View", nfc::dumpLen() > 0);
        draw::button(g, list_.button(2, 4), "Write", nfc::dumpLen() > 0 && nfc::dumpIsClassic());
        draw::button(g, list_.button(3, 4), "Emul", nfc::last() != nullptr);
    }

    void drawCard(Gfx& g, const Rect& a, int16_t x, const nfc::Card& c) {
        int16_t y = static_cast<int16_t>(a.y + 36);
        char uidbuf[32];
        nfc::formatUid(c.uid, c.uidLen, uidbuf, sizeof(uidbuf));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("UID", x, y);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        draw::fitted(g, uidbuf, x, static_cast<int16_t>(y + 14), static_cast<int16_t>(a.w - 2 * x));
        y += 38;
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("Type", x, y);
        g.setTextColor(theme::kText);
        draw::fitted(g, nfc::tagTypeName(c.sak, c.atqa), x, static_cast<int16_t>(y + 14),
                     static_cast<int16_t>(a.w - 2 * x));
        y += 36;
        char line[44];
        snprintf(line, sizeof(line), "SAK 0x%02X   ATQA 0x%04X   %u B", c.sak, c.atqa, c.uidLen);
        g.setTextColor(theme::kTextDim);
        g.drawString(line, x, y);
        // Recognition: have we dumped this UID before? Cached so the SD is scanned once per card.
        if (c.uidLen != knownLen_ || memcmp(c.uid, knownUid_, c.uidLen) != 0) {
            memcpy(knownUid_, c.uid, c.uidLen);
            knownLen_ = c.uidLen;
            known_ = nfc::recognize(c.uid, c.uidLen, knownName_, sizeof(knownName_));
        }
        if (known_) {
            y += 20;
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kCyan);
            char kl[52];
            snprintf(kl, sizeof(kl), "Seen before: %s", knownName_);
            draw::fitted(g, kl, x, y, static_cast<int16_t>(a.w - 2 * x));
        }
        const char* ndef = nfc::lastNdef();
        if (ndef[0]) {  // a decoded URL / text from the last NTAG dump
            y += 22;
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString("NDEF", x, y);
            g.setTextColor(theme::kAccent);
            draw::fitted(g, ndef, x, static_cast<int16_t>(y + 14), static_cast<int16_t>(a.w - 2 * x));
        }
    }

    void drawView(Gfx& g, const Rect& a) {
        const int len = nfc::dumpLen();
        const uint8_t* d = nfc::dumpData();
        const Rect& h = list_.header();
        char head[48];
        snprintf(head, sizeof(head), "dump %d B%s   %d/%d", len, nfc::dumpIsClassic() ? " Classic" : "",
                 offset_, len);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        draw::fitted(g, head, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));

        const int16_t x = static_cast<int16_t>(a.x + 8);
        int16_t y = static_cast<int16_t>(h.y + h.h + 4);
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        for (int r = 0; r < kRows; ++r) {
            const int base = offset_ + r * kCols;
            if (base >= len) break;
            char line[48];
            int p = snprintf(line, sizeof(line), "%03X ", base);
            for (int c = 0; c < kCols; ++c) {
                if (base + c < len) p += snprintf(line + p, sizeof(line) - p, "%02X ", d[base + c]);
                else p += snprintf(line + p, sizeof(line) - p, "   ");
            }
            g.setTextColor(theme::kAccent);
            g.drawString(line, x, y);
            char asc[kCols + 1];
            for (int c = 0; c < kCols; ++c) {
                const uint8_t v = (base + c < len) ? d[base + c] : ' ';
                asc[c] = (v >= 0x20 && v < 0x7F) ? static_cast<char>(v) : '.';
            }
            asc[kCols] = '\0';
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(asc, static_cast<int16_t>(a.w - 8), y);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            y += 16;
        }
        draw::arrowButton(g, list_.button(0, 3), true, offset_ > 0);
        draw::arrowButton(g, list_.button(1, 3), false, offset_ + kPage < len);
        draw::button(g, list_.button(2, 3), "Back");
    }

    void buildMessage() {
        switch (g_dumpResult) {
            case nfc::DumpResult::NoTag:
                snprintf(message_, sizeof(message_), "No tag - hold it on the reader and tap again.");
                break;
            case nfc::DumpResult::Empty:
                snprintf(message_, sizeof(message_), "Nothing to dump (a protected ISO 14443-4 card).");
                break;
            case nfc::DumpResult::NoSd:
                snprintf(message_, sizeof(message_), "No SD card - mount one in System first.");
                break;
            case nfc::DumpResult::Saved: {
                const char* name = strrchr(g_dumpPath, '/');
                snprintf(message_, sizeof(message_), "Saved %d B, %d read to %s - tap View", g_dumpBytes,
                         g_dumpReadable, name ? name + 1 : g_dumpPath);
                break;
            }
        }
    }

    void buildCloneMessage() {
        switch (g_cloneResult) {
            case nfc::WriteResult::NoTag:
                snprintf(message_, sizeof(message_), "No card - present a blank/magic one and tap again.");
                break;
            case nfc::WriteResult::Empty:
                snprintf(message_, sizeof(message_), "Dump a MIFARE Classic first, then Write.");
                break;
            case nfc::WriteResult::NotClassic:
                snprintf(message_, sizeof(message_), "Present a blank/magic MIFARE Classic to write to.");
                break;
            case nfc::WriteResult::Done:
                snprintf(message_, sizeof(message_), "Wrote %d/%d data blocks to the card.", g_cloneWritten,
                         g_cloneAttempted);
                break;
        }
    }

    void buildEmulMessage() {
        snprintf(message_, sizeof(message_),
                 g_emulResult ? "A reader read our UID." : "No reader (timed out).");
    }

    ListLayout list_;
    uint32_t lastDraw_ = 0;
    bool dumping_ = false;
    bool cloning_ = false;
    bool emulating_ = false;
    bool viewing_ = false;
    int offset_ = 0;
    char message_[72] = "";
    uint32_t messageAt_ = 0;
    uint8_t knownUid_[10] = {};  // recognition cache (so the SD is scanned once per card)
    uint8_t knownLen_ = 0;
    bool known_ = false;
    char knownName_[40] = "";
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::NfcScreen;
MANTIS_SCREEN(NfcScreen)

#endif  // MANTIS_HAS_DISPLAY
