// Mantis - screen "NFC": read a 13.56 MHz tag with the PN532, dump it to SD, view the dump, and
// write to a tag - clone a Classic, type an NDEF URL / text on the on-screen keyboard, or load a
// saved dump back from the card. No console: everything works from touch.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>
#include <SD.h>

#include <cstdio>
#include <cstring>

#include "core/worker.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/nfc/nfc.h"
#include "ui/draw.h"
#include "ui/keyboard.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/ui.h"  // navByButtons()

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

// NDEF write: the typed text goes here, then the worker writes it to a presented NTAG.
char g_typeText[96] = "";
bool g_typeUri = true;
nfc::WriteResult g_ndefResult = nfc::WriteResult::NoTag;
void ndefJob() {
    g_ndefResult = g_typeUri ? nfc::writeNdefUri(g_typeText, 4000) : nfc::writeNdefText(g_typeText, 4000);
}

int g_wdWritten = 0;
int g_wdAttempted = 0;
nfc::WriteResult g_wdResult = nfc::WriteResult::NoTag;
void writeDumpJob() { g_wdResult = nfc::writeDumpToTag(g_wdWritten, g_wdAttempted, 4000); }

int g_fmtPages = 0;
nfc::WriteResult g_fmtResult = nfc::WriteResult::NoTag;
void formatJob() { g_fmtResult = nfc::formatTag(g_fmtPages, 4000); }

uint8_t g_pwd[4] = {};
bool g_pwdSet = true;  // true = set a password, false = remove it
nfc::WriteResult g_pwdResult = nfc::WriteResult::NoTag;
void pwdJob() {
    g_pwdResult = g_pwdSet ? nfc::setNtagPassword(g_pwd, 4000) : nfc::removeNtagPassword(g_pwd, 4000);
}

class NfcScreen : public Screen {
public:
    const char* title() const override { return "NFC"; }
    const char* subtitle() const override { return "Read / copy / view 13.56 MHz tags (PN532)"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "NFC"; }  // its own entry under Modules
    const char* icon() const override { return "device"; }
    uint32_t requiredCaps() const override { return hal::CapNfc; }
    uint16_t order() const override { return 120; }

    void enter() override {
        messageAt_ = 0;
        dumping_ = cloning_ = emulating_ = writing_ = writingDump_ = formatting_ = pwdWriting_ = false;
        viewing_ = writeMenu_ = typing_ = picking_ = confirmFmt_ = secMenu_ = false;
        editingByte_ = editingKey_ = reviewAfterDump_ = pwdEntry_ = false;
        offset_ = 0;
        viewSel_ = 0;
        nfc::start();
    }
    void leave() override {
        if (nfc::emulating()) nfc::emulateStop();
        nfc::stop();
    }

    bool update() override {
        if (dumping_ || cloning_ || writing_ || writingDump_ || formatting_ || pwdWriting_) {
            if (worker::consumeDone()) {
                const bool wasClone = cloning_, wasWrite = writing_, wasWd = writingDump_, wasFmt = formatting_;
                const bool wasDump = dumping_, wasPwd = pwdWriting_;
                dumping_ = cloning_ = writing_ = writingDump_ = formatting_ = pwdWriting_ = false;
                if (wasPwd) buildPwdMessage();
                else if (wasFmt) buildFormatMessage();
                else if (wasWd) buildWriteDumpMessage();
                else if (wasWrite) buildNdefMessage();
                else if (wasClone) buildCloneMessage();
                else buildMessage();
                messageAt_ = millis();
                if (wasDump && reviewAfterDump_) {  // re-read after +Key: go straight back to the view
                    reviewAfterDump_ = false;
                    viewing_ = true;
                }
            }
            return true;
        }
        if (emulating_) return true;  // keep the spinner animating and the read count fresh
        if (viewing_ || writeMenu_ || typing_ || picking_ || confirmFmt_ || secMenu_) return false;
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
        if (dumping_ || cloning_ || writing_ || writingDump_ || formatting_ || pwdWriting_) {
            draw::spinner(g, a.x + a.w / 2, a.y + a.h / 2 - 18, 14, theme::kAccent);
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kAccent);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            const char* l = pwdWriting_    ? "Password..."
                            : formatting_  ? "Formatting..."
                            : writingDump_ ? "Writing dump..."
                            : writing_     ? "Writing NDEF..."
                            : cloning_     ? "Writing to card..."
                                           : "Dumping to SD...";
            g.drawString(l, a.x + a.w / 2, a.y + a.h / 2 + 20);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.drawString("hold the tag still", a.x + a.w / 2, a.y + a.h / 2 + 42);
            return;
        }
        if (emulating_) { drawEmulating(g, a); return; }
        if (confirmFmt_) { drawConfirmFmt(g, a); return; }
        if (secMenu_) { drawSecMenu(g, a); return; }
        if (typing_) { kb_.draw(g, a); return; }
        if (picking_) { drawPicker(g, a); return; }
        if (writeMenu_) { drawWriteMenu(g, a); return; }
        if (viewing_) drawView(g, a);
        else drawInfo(g, a);
    }

    bool tap(int16_t x, int16_t y, const Rect& a) override {
        list_.place(a);
        if (emulating_) return tapEmulating(x, y, a);
        if (confirmFmt_) return tapConfirmFmt(x, y, a);
        if (secMenu_) return tapSecMenu(x, y, a);
        if (typing_) return tapTyping(x, y, a);
        if (picking_) return tapPicker(x, y, a);
        if (writeMenu_) return tapWriteMenu(x, y, a);
        if (viewing_) return tapView(x, y, a);
        return tapInfo(x, y);
    }

    // Step back one sub-view (keyboard -> write menu -> info; picker -> write menu; hex view -> info).
    // The status-bar Back arrow and the Back key both come here first; false on the base view lets
    // the UI leave to the menu.
    bool back() override {
        if (emulating_) { stopEmulating(); return true; }
        if (confirmFmt_) { confirmFmt_ = false; writeMenu_ = true; return true; }
        if (secMenu_) { secMenu_ = false; writeMenu_ = true; return true; }
        if (typing_) {
            typing_ = false;
            if (editingKey_) { editingKey_ = false; viewing_ = true; }
            else if (editingByte_) { editingByte_ = false; viewing_ = true; }
            else if (pwdEntry_) { pwdEntry_ = false; secMenu_ = true; }
            else writeMenu_ = true;
            return true;
        }
        if (picking_) { picking_ = false; writeMenu_ = true; return true; }
        if (writeMenu_) { writeMenu_ = false; return true; }
        if (viewing_) { viewing_ = false; return true; }
        return false;
    }

    // Joystick navigation: Up/Down move the selection, OK presses it, Back steps out of the current
    // sub-view (via back(), which on the base view lets the UI leave the screen). Mirrors the touch.
    bool buttons(uint8_t fired) override {
        if (dumping_ || cloning_ || writing_ || writingDump_ || formatting_ || pwdWriting_) return true;
        if (typing_ && (fired & hal::BtnBack)) {  // the keyboard: Back moves along the row
            kb_.moveLeft();
            return true;
        }
        if (fired & hal::BtnBack) return back();  // sub-view back, or false to leave the screen
        if (emulating_) {
            if (fired & hal::BtnOk) stopEmulating();  // OK or Back (above) stops emulating
            return true;
        }
        if (secMenu_) {
            if (fired & hal::BtnUp) secSel_ = (secSel_ + 2) % 3;
            if (fired & hal::BtnDown) secSel_ = (secSel_ + 1) % 3;
            if (fired & hal::BtnOk) activateSecMenu(secSel_);
            return true;
        }
        if (confirmFmt_) {
            if (fired & hal::BtnUp) fmtSel_ = 0;
            if (fired & hal::BtnDown) fmtSel_ = 1;
            if (fired & hal::BtnOk) {
                if (fmtSel_ == 0) { confirmFmt_ = false; if (worker::start(&formatJob)) formatting_ = true; }
                else { confirmFmt_ = false; writeMenu_ = true; }
            }
            return true;
        }
        if (typing_) {
            if (fired & hal::BtnUp) kb_.moveSelection(-1);
            if (fired & hal::BtnDown) kb_.moveSelection(+1);
            if (fired & hal::BtnOk) {
                const Keyboard::Result r = kb_.activate();
                if (r == Keyboard::Result::Done) finishTyping();
                else if (r == Keyboard::Result::Cancel) { typing_ = false; writeMenu_ = true; }
            }
            return true;
        }
        if (picking_) {
            if ((fired & hal::BtnUp) && pickSel_ > 0) --pickSel_;
            if ((fired & hal::BtnDown) && pickSel_ + 1 < pickCount_) ++pickSel_;
            if (fired & hal::BtnOk) loadPick(pickSel_);
            return true;
        }
        if (writeMenu_) {
            if (fired & hal::BtnUp) menuSel_ = (menuSel_ + kMenuItems - 1) % kMenuItems;
            if (fired & hal::BtnDown) menuSel_ = (menuSel_ + 1) % kMenuItems;
            if (fired & hal::BtnOk) activateWriteMenu(menuSel_);
            return true;
        }
        if (viewing_) {
            const int len = nfc::dumpLen();
            if ((fired & hal::BtnUp) && viewSel_ > 0) --viewSel_;
            if ((fired & hal::BtnDown) && viewSel_ + 1 < len) ++viewSel_;
            if (viewSel_ < offset_ || viewSel_ >= offset_ + kPage) offset_ = (viewSel_ / kPage) * kPage;
            if (fired & hal::BtnOk) editByte(viewSel_);
            return true;
        }
        // Base info view: cycle the four footer actions; Back (handled above) leaves the screen.
        if (fired & hal::BtnUp) infoSel_ = (infoSel_ + 3) % 4;
        if (fired & hal::BtnDown) infoSel_ = (infoSel_ + 1) % 4;
        if (fired & hal::BtnOk) { activateInfo(infoSel_); return true; }
        return (fired & (hal::BtnUp | hal::BtnDown)) != 0;
    }

private:
    // ---- info view (a presented tag, and the four actions) ------------------------------------

    static constexpr int16_t kLabelW = 30;  // width of the "%03X" offset label in the hex view
    static constexpr int16_t kCellW = 26;   // width of one byte cell
    static constexpr int16_t kRowH = 16;    // height of one hex row
    Rect cellRect(const Rect& a, int r, int c) const {
        const Rect& h = list_.header();
        return {static_cast<int16_t>(a.x + 8 + kLabelW + c * kCellW),
                static_cast<int16_t>(h.y + h.h + 4 + r * kRowH), kCellW, kRowH};
    }

    static uint32_t parseHex(const char* s) {
        uint32_t v = 0;
        for (const char* p = s; *p != '\0'; ++p) {
            const char c = *p;
            int d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else continue;
            v = (v << 4) | static_cast<uint32_t>(d);
        }
        return v;
    }

    // Open the hex keypad to change one byte of the dump (then Write dump to tag persists it).
    void editByte(int i) {
        if (i < 0 || i >= nfc::dumpLen()) return;
        editIdx_ = i;
        editingByte_ = true;
        char cur[4];
        snprintf(cur, sizeof(cur), "%02X", nfc::dumpData()[i]);
        char prompt[24];
        snprintf(prompt, sizeof(prompt), "Byte %03X =", i);
        kb_.open(prompt, cur, 2, false, true);  // 2 hex digits
        viewing_ = false;
        typing_ = true;
    }

    // Open the hex keypad to add a MIFARE key, then re-read the card with the enlarged dictionary.
    void addKeyAndReread() {
        editingKey_ = true;
        kb_.open("MIFARE key (6 bytes hex)", "", 12, false, true);
        viewing_ = false;
        typing_ = true;
    }

    bool tapView(int16_t x, int16_t y, const Rect& a) {
        const bool classic = nfc::dumpIsClassic();
        const int nb = classic ? 4 : 3;
        if (list_.button(0, nb).contains(x, y)) {
            if (offset_ == 0) return false;
            offset_ = offset_ >= kPage ? offset_ - kPage : 0;
            return true;
        }
        if (list_.button(1, nb).contains(x, y)) {
            if (offset_ + kPage >= nfc::dumpLen()) return false;
            offset_ += kPage;
            return true;
        }
        if (classic && list_.button(2, 4).contains(x, y)) {
            addKeyAndReread();
            return true;
        }
        if (list_.button(classic ? 3 : 2, nb).contains(x, y)) {
            viewing_ = false;
            return true;
        }
        const int len = nfc::dumpLen();  // a tap on a byte cell edits it
        for (int r = 0; r < kRows; ++r) {
            for (int c = 0; c < kCols; ++c) {
                const int idx = offset_ + r * kCols + c;
                if (idx >= len) return false;
                if (cellRect(a, r, c).contains(x, y)) {
                    viewSel_ = idx;
                    editByte(idx);
                    return true;
                }
            }
        }
        return false;
    }

    // The four footer actions (Dump / View / Write / Emul), shared by touch and the joystick.
    void activateInfo(int i) {
        switch (i) {
            case 0:  // Dump
                if (worker::start(&dumpJob)) dumping_ = true;
                break;
            case 1:  // View the last dump
                if (nfc::dumpLen() > 0) { viewing_ = true; offset_ = 0; viewSel_ = 0; }
                break;
            case 2:  // Write: open the submenu
                writeMenu_ = true;
                menuSel_ = 0;
                break;
            case 3:  // Emulate: full NTAG dump if present, else the last UID (continuous, until Stop)
                if ((nfc::last() != nullptr || nfc::dumpLen() > 0) && nfc::emulateStart()) emulating_ = true;
                break;
        }
    }

    void stopEmulating() {
        nfc::emulateStop();
        snprintf(message_, sizeof(message_), "Stopped emulating (read %d time%s).", nfc::emulateReads(),
                 nfc::emulateReads() == 1 ? "" : "s");
        messageAt_ = millis();
        emulating_ = false;
    }

    // Emulation runs until Stop, so a phone/reader has time to come close. A spinner, the UID being
    // presented, a live read count, and a Stop button.
    void drawEmulating(Gfx& g, const Rect& a) {
        draw::spinner(g, a.x + a.w / 2, a.y + 70, 14, theme::kAccent);
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(nfc::emulateFull() ? "Emulating tag" : "Emulating UID", a.x + a.w / 2, a.y + 108);
        const nfc::Card* c = nfc::last();
        if (c != nullptr) {
            char uidbuf[32];
            nfc::formatUid(c->uid, c->uidLen, uidbuf, sizeof(uidbuf));
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            g.drawString(uidbuf, a.x + a.w / 2, a.y + 132);
        }
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString("hold a phone or reader near it", a.x + a.w / 2, a.y + 156);
        char reads[28];
        snprintf(reads, sizeof(reads), "read %d time%s", nfc::emulateReads(),
                 nfc::emulateReads() == 1 ? "" : "s");
        g.setTextColor(nfc::emulateReads() > 0 ? theme::kAccent : theme::kTextDim);
        g.drawString(reads, a.x + a.w / 2, a.y + 176);
        draw::button(g, stopButton(a), "Stop");
        if (navByButtons()) highlight(g, stopButton(a));
    }

    Rect stopButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 52), static_cast<int16_t>(a.w - 24), 40};
    }

    bool tapEmulating(int16_t x, int16_t y, const Rect& a) {
        if (stopButton(a).contains(x, y)) {
            stopEmulating();
            return true;
        }
        return false;
    }

    bool tapInfo(int16_t x, int16_t y) {
        for (int i = 0; i < 4; ++i) {
            if (list_.button(i, 4).contains(x, y)) {
                infoSel_ = i;
                activateInfo(i);
                return true;
            }
        }
        return false;
    }

    // ---- write submenu ------------------------------------------------------------------------

    static constexpr int kMenuItems = 8;
    Rect menuButton(const Rect& a, int i) const {
        return {12, static_cast<int16_t>(a.y + 20 + i * 33), static_cast<int16_t>(a.w - 24), 28};
    }
    bool cloneReady() const { return nfc::dumpLen() > 0 && nfc::dumpIsClassic(); }

    void drawWriteMenu(Gfx& g, const Rect& a) {
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Write to a tag", a.x + 12, a.y + 4);
        draw::button(g, menuButton(a, 0), "Clone to blank Classic", cloneReady());
        draw::button(g, menuButton(a, 1), "Write dump to tag", nfc::dumpLen() > 0);
        draw::button(g, menuButton(a, 2), "Write NDEF URL");
        draw::button(g, menuButton(a, 3), "Write NDEF text");
        draw::button(g, menuButton(a, 4), "Format / erase tag");
        draw::button(g, menuButton(a, 5), "Password (NTAG)");
        draw::button(g, menuButton(a, 6), "Load saved dump (SD)");
        draw::button(g, menuButton(a, 7), "Back");
        if (navByButtons()) highlight(g, menuButton(a, menuSel_));
    }

    void activateWriteMenu(int i) {
        switch (i) {
            case 0:  // Clone the in-RAM dump to a blank Classic
                if (cloneReady()) {
                    writeMenu_ = false;
                    if (worker::start(&cloneJob)) cloning_ = true;
                }
                break;
            case 1:  // Write the current dump back onto a presented tag
                if (nfc::dumpLen() > 0) {
                    writeMenu_ = false;
                    if (worker::start(&writeDumpJob)) writingDump_ = true;
                }
                break;
            case 2:  // type an NDEF URL
                g_typeUri = true;
                kb_.open("NDEF URL (e.g. example.com)", nfc::lastNdef(), 80);
                writeMenu_ = false;
                typing_ = true;
                break;
            case 3:  // type NDEF text
                g_typeUri = false;
                kb_.open("NDEF text", nfc::lastNdef(), 80);
                writeMenu_ = false;
                typing_ = true;
                break;
            case 4:  // format / erase an NTAG (destructive: confirm first)
                writeMenu_ = false;
                confirmFmt_ = true;
                break;
            case 5:  // NTAG password: set / remove
                writeMenu_ = false;
                secMenu_ = true;
                secSel_ = 0;
                break;
            case 6:  // load a saved dump from the card
                openPicker();
                break;
            case 7:  // back
                writeMenu_ = false;
                break;
        }
    }

    // ---- NTAG password submenu ----------------------------------------------------------------

    Rect secButton(const Rect& a, int i) const {
        return {12, static_cast<int16_t>(a.y + 40 + i * 48), static_cast<int16_t>(a.w - 24), 40};
    }

    void drawSecMenu(Gfx& g, const Rect& a) {
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("NTAG password", a.x + 12, a.y + 8);
        draw::button(g, secButton(a, 0), "Set password");
        draw::button(g, secButton(a, 1), "Remove password");
        draw::button(g, secButton(a, 2), "Back");
        if (navByButtons()) highlight(g, secButton(a, secSel_));
    }

    void activateSecMenu(int i) {
        if (i == 0 || i == 1) {
            g_pwdSet = (i == 0);
            pwdEntry_ = true;
            kb_.open(g_pwdSet ? "New password (4 bytes hex)" : "Current password (4 bytes hex)", "", 8,
                     false, true);
            secMenu_ = false;
            typing_ = true;
        } else {
            secMenu_ = false;
            writeMenu_ = true;
        }
    }

    bool tapSecMenu(int16_t x, int16_t y, const Rect& a) {
        for (int i = 0; i < 3; ++i) {
            if (secButton(a, i).contains(x, y)) {
                secSel_ = i;
                activateSecMenu(i);
                return true;
            }
        }
        return false;
    }

    bool tapWriteMenu(int16_t x, int16_t y, const Rect& a) {
        for (int i = 0; i < kMenuItems; ++i) {
            if (menuButton(a, i).contains(x, y)) {
                menuSel_ = i;
                activateWriteMenu(i);
                return true;
            }
        }
        return false;
    }

    // ---- format confirmation (destructive) ----------------------------------------------------

    Rect fmtYesButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 100), static_cast<int16_t>(a.w - 24), 40};
    }
    Rect fmtCancelButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 52), static_cast<int16_t>(a.w - 24), 40};
    }

    void drawConfirmFmt(Gfx& g, const Rect& a) {
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kError);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Erase this tag?", a.x + 12, a.y + 16);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kText);
        draw::wrapped(g, "Writes an empty NDEF and zeros the user pages of a presented NTAG/Ultralight. "
                         "The data cannot be recovered.",
                      a.x + 12, static_cast<int16_t>(a.y + 44), static_cast<int16_t>(a.w - 24), 16);
        draw::button(g, fmtYesButton(a), "Yes, erase");
        draw::button(g, fmtCancelButton(a), "Cancel");
        if (navByButtons()) highlight(g, fmtSel_ == 0 ? fmtYesButton(a) : fmtCancelButton(a));
    }

    bool tapConfirmFmt(int16_t x, int16_t y, const Rect& a) {
        if (fmtYesButton(a).contains(x, y)) {
            confirmFmt_ = false;
            if (worker::start(&formatJob)) formatting_ = true;
            return true;
        }
        if (fmtCancelButton(a).contains(x, y)) {
            confirmFmt_ = false;
            writeMenu_ = true;
            return true;
        }
        return false;
    }

    // ---- on-screen keyboard (NDEF URL / text) -------------------------------------------------

    // A keyboard confirm: add a MIFARE key and re-read, set the edited byte, or write the typed NDEF.
    void finishTyping() {
        typing_ = false;
        if (editingKey_) {
            editingKey_ = false;
            if (kb_.length() > 0) nfc::addKey(kb_.text());
            if (worker::start(&dumpJob)) { dumping_ = true; reviewAfterDump_ = true; }  // re-read the card
            else viewing_ = true;
            return;
        }
        if (editingByte_) {
            if (kb_.length() > 0) nfc::dumpSetByte(editIdx_, static_cast<uint8_t>(parseHex(kb_.text()) & 0xFF));
            editingByte_ = false;
            viewing_ = true;  // back to the hex view
            return;
        }
        if (pwdEntry_) {
            pwdEntry_ = false;
            const uint32_t v = parseHex(kb_.text());  // 8 hex digits -> 4 bytes, big-endian
            g_pwd[0] = static_cast<uint8_t>(v >> 24);
            g_pwd[1] = static_cast<uint8_t>(v >> 16);
            g_pwd[2] = static_cast<uint8_t>(v >> 8);
            g_pwd[3] = static_cast<uint8_t>(v);
            if (worker::start(&pwdJob)) pwdWriting_ = true;
            return;
        }
        if (kb_.length() == 0) return;  // nothing typed: just close
        snprintf(g_typeText, sizeof(g_typeText), "%s", kb_.text());
        if (worker::start(&ndefJob)) writing_ = true;
    }

    bool tapTyping(int16_t x, int16_t y, const Rect& a) {
        switch (kb_.tap(x, y, a)) {
            case Keyboard::Result::Done:
                finishTyping();
                return true;
            case Keyboard::Result::Cancel:
                typing_ = false;
                if (editingKey_) { editingKey_ = false; viewing_ = true; }     // back to the hex view
                else if (editingByte_) { editingByte_ = false; viewing_ = true; }
                else if (pwdEntry_) { pwdEntry_ = false; secMenu_ = true; }     // back to the password menu
                else writeMenu_ = true;                                        // back to the write menu
                return true;
            case Keyboard::Result::Changed:
                return true;
            case Keyboard::Result::None:
                return false;
        }
        return false;
    }

    // ---- load a saved dump from the SD card ---------------------------------------------------

    void openPicker() {
        pickCount_ = 0;
        if (sdcard::mounted()) {
            File d = SD.open("/mantis/nfc");
            if (d && d.isDirectory()) {
                for (File f = d.openNextFile(); f && pickCount_ < kMaxPick; f = d.openNextFile()) {
                    const char* fn = f.name();
                    const char* slash = strrchr(fn, '/');
                    const char* base = slash ? slash + 1 : fn;
                    if (!f.isDirectory() && strstr(base, ".bin") != nullptr) {
                        strlcpy(picks_[pickCount_].name, base, sizeof(picks_[pickCount_].name));
                        picks_[pickCount_].size = f.size();
                        ++pickCount_;
                    }
                    f.close();
                }
            }
            if (d) d.close();
        }
        pickList_.reset();
        pickSel_ = 0;
        writeMenu_ = false;
        picking_ = true;
    }

    void loadPick(int i) {
        if (i < 0 || i >= pickCount_) return;
        char path[64];
        snprintf(path, sizeof(path), "/mantis/nfc/%s", picks_[i].name);
        int bytes = 0;
        const bool ok = nfc::loadDump(path, bytes);
        picking_ = false;
        if (ok) snprintf(message_, sizeof(message_), "Loaded %d B - View, or Write to clone it.", bytes);
        else snprintf(message_, sizeof(message_), "Could not read that dump.");
        messageAt_ = millis();
    }

    void drawPicker(Gfx& g, const Rect& a) {
        pickList_.place(a);
        pickList_.clamp(pickCount_);
        // Keep the joystick-selected row on the visible page.
        if (navByButtons() && pickCount_ > 0) {
            while (pickSel_ < pickList_.first()) pickList_.page(-1, pickCount_);
            while (pickSel_ >= pickList_.first() + pickList_.rows()) pickList_.page(+1, pickCount_);
        }
        const Rect& h = pickList_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kText);
        g.drawString("Load a dump from /mantis/nfc", h.x + 8, h.y + h.h / 2);
        if (pickCount_ == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(sdcard::mounted() ? "No .bin dumps yet." : "No SD card mounted.",
                         pickList_.row(0).x + 8, pickList_.row(0).y + 10);
        }
        for (int v = 0; v < pickList_.rows() && pickList_.first() + v < pickCount_; ++v) {
            const Rect r = pickList_.row(v);
            const Pick& p = picks_[pickList_.first() + v];
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            draw::fitted(g, p.name, r.x + 8, r.y + r.h / 2 - 6, static_cast<int16_t>(r.w - 70));
            char sz[16];
            snprintf(sz, sizeof(sz), "%lu B", static_cast<unsigned long>(p.size));
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.drawString(sz, r.x + r.w - 6, r.y + r.h / 2);
            g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
            if (navByButtons() && pickList_.first() + v == pickSel_) highlight(g, r);
        }
        pickList_.drawFrame(g, pickCount_);
        draw::arrowButton(g, pickList_.button(0, 3), true, pickList_.canPage(-1, pickCount_));
        draw::arrowButton(g, pickList_.button(1, 3), false, pickList_.canPage(+1, pickCount_));
        draw::button(g, pickList_.button(2, 3), "Back");
    }

    bool tapPicker(int16_t x, int16_t y, const Rect& a) {
        pickList_.place(a);
        if (pickList_.button(0, 3).contains(x, y)) return pickList_.page(-1, pickCount_);
        if (pickList_.button(1, 3).contains(x, y)) return pickList_.page(+1, pickCount_);
        if (pickList_.button(2, 3).contains(x, y)) {
            picking_ = false;
            return true;
        }
        const int row = pickList_.hit(x, y, pickCount_);
        if (row < 0 || row >= pickCount_) return false;
        pickSel_ = row;
        loadPick(row);
        return true;
    }

    // ---- info / card / hex view ----------------------------------------------------------------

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
        draw::button(g, list_.button(2, 4), "Write");
        draw::button(g, list_.button(3, 4), "Emul", nfc::last() != nullptr || nfc::dumpLen() > 0);
        if (navByButtons()) highlight(g, list_.button(infoSel_, 4));
    }

    // A joystick selection cursor: an accent frame inside a button or row rect.
    static void highlight(Gfx& g, const Rect& r) {
        g.drawRoundRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 5, theme::kAccent);
        g.drawRoundRect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, 4, theme::kAccent);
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
        char head[40];
        snprintf(head, sizeof(head), "%03X/%d  tap a byte to edit", offset_, len);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        draw::fitted(g, head, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));

        const int16_t x = static_cast<int16_t>(a.x + 8);
        const int16_t baseY = static_cast<int16_t>(h.y + h.h + 4);
        const bool cursor = navByButtons();
        g.setFont(theme::kFontSmall);
        for (int r = 0; r < kRows; ++r) {
            const int base = offset_ + r * kCols;
            if (base >= len) break;
            const int16_t y = static_cast<int16_t>(baseY + r * kRowH);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kTextDim);
            char lbl[6];
            snprintf(lbl, sizeof(lbl), "%03X", base);
            g.drawString(lbl, x, y);
            for (int c = 0; c < kCols && base + c < len; ++c) {
                const int idx = base + c;
                const Rect cell = cellRect(a, r, c);
                if (cursor && idx == viewSel_) {
                    g.fillRoundRect(cell.x - 1, static_cast<int16_t>(cell.y - 1), cell.w, cell.h, 3,
                                    theme::kPanelSel);
                    g.drawRoundRect(cell.x - 1, static_cast<int16_t>(cell.y - 1), cell.w, cell.h, 3,
                                    theme::kAccent);
                }
                char hx[4];
                snprintf(hx, sizeof(hx), "%02X", d[idx]);
                g.setTextColor(theme::kAccent);
                g.setTextDatum(lgfx::textdatum_t::top_left);
                g.drawString(hx, cell.x, y);
            }
            char asc[kCols + 1];
            for (int c = 0; c < kCols; ++c) {
                const uint8_t v = (base + c < len) ? d[base + c] : ' ';
                asc[c] = (v >= 0x20 && v < 0x7F) ? static_cast<char>(v) : '.';
            }
            asc[kCols] = '\0';
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(asc, static_cast<int16_t>(a.w - 8), y);
        }
        if (nfc::dumpIsClassic()) {  // a Classic may have unread sectors: offer adding a key and re-reading
            draw::arrowButton(g, list_.button(0, 4), true, offset_ > 0);
            draw::arrowButton(g, list_.button(1, 4), false, offset_ + kPage < len);
            draw::button(g, list_.button(2, 4), "+Key");
            draw::button(g, list_.button(3, 4), "Back");
        } else {
            draw::arrowButton(g, list_.button(0, 3), true, offset_ > 0);
            draw::arrowButton(g, list_.button(1, 3), false, offset_ + kPage < len);
            draw::button(g, list_.button(2, 3), "Back");
        }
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

    void buildWriteDumpMessage() {
        switch (g_wdResult) {
            case nfc::WriteResult::NoTag:
                snprintf(message_, sizeof(message_), "No tag - present one and tap again.");
                break;
            case nfc::WriteResult::Empty:
                snprintf(message_, sizeof(message_), "No dump in memory - dump or load one first.");
                break;
            case nfc::WriteResult::NotClassic:
                snprintf(message_, sizeof(message_), "This tag type cannot be written.");
                break;
            case nfc::WriteResult::Done:
                snprintf(message_, sizeof(message_), "Wrote %d/%d blocks back to the tag.", g_wdWritten,
                         g_wdAttempted);
                break;
        }
    }

    void buildFormatMessage() {
        switch (g_fmtResult) {
            case nfc::WriteResult::NoTag:
                snprintf(message_, sizeof(message_), "No tag - present an NTAG and tap again.");
                break;
            case nfc::WriteResult::NotClassic:
                snprintf(message_, sizeof(message_), "Only NTAG/Ultralight can be formatted.");
                break;
            case nfc::WriteResult::Empty:
                snprintf(message_, sizeof(message_), "Nothing to do.");
                break;
            case nfc::WriteResult::Done:
                snprintf(message_, sizeof(message_), "Formatted %d pages (empty NDEF).", g_fmtPages);
                break;
        }
    }

    void buildPwdMessage() {
        switch (g_pwdResult) {
            case nfc::WriteResult::NoTag:
                snprintf(message_, sizeof(message_), "No tag - present an NTAG and try again.");
                break;
            case nfc::WriteResult::NotClassic:
                snprintf(message_, sizeof(message_), "Not a password-capable NTAG (213/215/216).");
                break;
            case nfc::WriteResult::Empty:
                snprintf(message_, sizeof(message_),
                         g_pwdSet ? "Could not set it (already protected?)." : "Wrong password, or not protected.");
                break;
            case nfc::WriteResult::Done:
                snprintf(message_, sizeof(message_), g_pwdSet ? "Password set on the tag." : "Password removed.");
                break;
        }
    }

    void buildNdefMessage() {
        switch (g_ndefResult) {
            case nfc::WriteResult::Done:
                snprintf(message_, sizeof(message_), "Wrote NDEF %s: %s", g_typeUri ? "URL" : "text", g_typeText);
                break;
            case nfc::WriteResult::NoTag:
                snprintf(message_, sizeof(message_), "No tag - present an NTAG and try again.");
                break;
            case nfc::WriteResult::NotClassic:
                snprintf(message_, sizeof(message_), "Present an NTAG/Ultralight (NDEF is not for Classic).");
                break;
            case nfc::WriteResult::Empty:
                snprintf(message_, sizeof(message_), "Too long for this tag.");
                break;
        }
    }

    struct Pick {
        char name[40];
        uint32_t size;
    };
    static constexpr int kMaxPick = 32;

    ListLayout list_;
    ListLayout pickList_;
    Keyboard kb_;
    uint32_t lastDraw_ = 0;
    bool dumping_ = false;
    bool cloning_ = false;
    bool emulating_ = false;
    bool writing_ = false;
    bool writingDump_ = false;
    bool formatting_ = false;
    bool viewing_ = false;
    bool writeMenu_ = false;
    bool typing_ = false;
    bool picking_ = false;
    bool confirmFmt_ = false;
    bool secMenu_ = false;      // NTAG password submenu
    bool pwdEntry_ = false;     // the keyboard is entering a password
    bool pwdWriting_ = false;   // a set/remove password job is running
    int secSel_ = 0;            // password submenu selection (joystick)
    int offset_ = 0;
    int infoSel_ = 0;   // selected footer action (joystick), 0..3
    int menuSel_ = 0;   // selected write-menu option (joystick), 0..6
    int fmtSel_ = 0;    // format confirm: 0 = Yes, 1 = Cancel
    int pickSel_ = 0;   // selected dump in the SD picker (joystick)
    int viewSel_ = 0;   // selected byte in the hex view (tap or joystick), for the editor
    bool editingByte_ = false;  // the keyboard is editing a dump byte (not an NDEF)
    bool editingKey_ = false;   // the keyboard is entering a MIFARE key to add and re-read
    bool reviewAfterDump_ = false;  // reopen the hex view when the +Key re-read finishes
    int editIdx_ = 0;
    Pick picks_[kMaxPick];
    int pickCount_ = 0;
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
