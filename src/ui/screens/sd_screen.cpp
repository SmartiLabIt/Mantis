// Mantis - screen "SD card": browse the card and erase it.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>
#include <SD.h>

#include <cstdio>
#include <cstring>

#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/webshare/webshare.h"  // step aside while the card is served over Wi-Fi
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/ui.h"  // openScreenTitled (the Web share button)

namespace mantis::ui {

namespace {

enum class View { Browse, Confirm };

struct Entry {
    char name[40];
    uint32_t size;
    bool dir;
};

void humanSize(uint32_t bytes, char* buf, size_t size) {
    if (bytes >= 1024u * 1024u) snprintf(buf, size, "%.1f MB", bytes / (1024.0 * 1024.0));
    else if (bytes >= 1024u) snprintf(buf, size, "%.0f KB", bytes / 1024.0);
    else snprintf(buf, size, "%lu B", static_cast<unsigned long>(bytes));
}

class SdScreen : public Screen {
public:
    const char* title() const override { return "SD card"; }
    const char* subtitle() const override { return sdcard::mounted() ? "Browse and erase" : "No card"; }
    uint32_t requiredCaps() const override { return hal::CapSdCard; }
    const char* icon() const override { return "sd"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Storage"; }
    uint16_t order() const override { return 160; }

    void enter() override {
        view_ = View::Browse;
        strcpy(path_, "/");
        msgAt_ = 0;
        mountAt_ = 0;
        if (sdcard::mounted() && !webshare::active()) {
            readDir();
            refreshInfo();
        }
    }

    bool update() override {
        // The Mount button sets mountAt_; do the (blocking) mount a frame later so "Mounting..." is
        // already on screen, then report the result - so a tap always gives visible feedback.
        if (mountAt_ != 0 && static_cast<int32_t>(millis() - mountAt_) >= 0) {
            mountAt_ = 0;
            if (sdcard::mount()) {
                strcpy(path_, "/");
                readDir();
                refreshInfo();
                snprintf(msg_, sizeof(msg_), "Mounted");
                msgOk_ = true;
            } else {
                snprintf(msg_, sizeof(msg_), "No answer from the card");
                msgOk_ = false;
            }
            msgAt_ = millis();
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& area) override {
        if (!sdcard::mounted()) {
            drawNoCard(g, area);
            return;
        }
        if (webshare::active()) {  // the web file server owns the card while it is sharing
            drawShared(g, area);
            return;
        }
        if (view_ == View::Confirm) {
            drawConfirm(g, area);
            return;
        }
        drawBrowse(g, area);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        if (!sdcard::mounted()) return tapNoCard(x, y, area);
        if (webshare::active()) return false;  // shared: stop it from the Web Browser screen to browse here
        if (view_ == View::Confirm) return tapConfirm(x, y, area);
        return tapBrowse(x, y, area);
    }

    void drawShared(Gfx& g, const Rect& a) {
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Shared over Wi-Fi", 12, static_cast<int16_t>(a.y + 16));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::wrapped(g, "The card is being served by the Web Browser. Stop sharing there to browse the "
                         "files on the device.",
                      12, static_cast<int16_t>(a.y + 44), static_cast<int16_t>(a.w - 24), 16);
    }

private:
    // ---- no card ------------------------------------------------------------------------------

    Rect mountButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 52), static_cast<int16_t>(a.w - 24), 40};
    }

    void drawNoCard(Gfx& g, const Rect& a) {
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("No card mounted.", 12, a.y + 16);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::wrapped(g, "Insert a FAT32 or exFAT card, then tap Mount.", 12, a.y + 42,
                      static_cast<int16_t>(a.w - 24), 16);
        draw::button(g, mountButton(a), "Mount");
        if (msgAt_ != 0 && millis() - msgAt_ < 4000) {
            const uint16_t col = mountAt_ != 0 ? theme::kTextDim : (msgOk_ ? theme::kAccent : theme::kError);
            g.setFont(theme::kFontSmall);
            g.setTextColor(col);
            g.setTextDatum(lgfx::textdatum_t::bottom_center);
            g.drawString(msg_, static_cast<int16_t>(a.x + a.w / 2),
                         static_cast<int16_t>(mountButton(a).y - 8));
        }
    }

    bool tapNoCard(int16_t x, int16_t y, const Rect& a) {
        if (!mountButton(a).contains(x, y)) return false;
        snprintf(msg_, sizeof(msg_), "Mounting...");  // shown now; the mount runs next frame (see update)
        msgAt_ = millis();
        mountAt_ = millis() + 80;  // a short delay so "Mounting..." is drawn before the blocking mount
        return true;
    }

    // ---- browse -------------------------------------------------------------------------------

    void readDir() {
        count_ = 0;
        File d = SD.open(path_);
        if (d && d.isDirectory()) {
            for (File f = d.openNextFile(); f && count_ < kMax; f = d.openNextFile()) {
                strlcpy(entries_[count_].name, f.name(), sizeof(entries_[count_].name));
                entries_[count_].size = f.size();
                entries_[count_].dir = f.isDirectory();
                ++count_;
                f.close();
            }
        }
        if (d) d.close();
        list_.reset();
    }

    // Used/total space is read once here (SD.usedBytes() scans the whole FAT - seconds on a large
    // card), never from draw(), so the periodic status-bar redraw cannot block the UI loop and starve
    // touch sampling (which was losing the Back tap).
    void refreshInfo() { haveInfo_ = sdcard::info(info_); }

    bool atRoot() const { return strcmp(path_, "/") == 0; }

    void drawBrowse(Gfx& g, const Rect& a) {
        list_.place(a);
        const int rows = count_ + (atRoot() ? 0 : 1);  // a ".." row when not at root
        list_.clamp(rows);
        const Rect& h = list_.header();

        // Header: path and free space.
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kText);
        draw::fitted(g, path_, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 90));
        if (haveInfo_) {
            char v[24];
            snprintf(v, sizeof(v), "%.1f/%.1f GB", info_.usedBytes / 1e9, info_.totalBytes / 1e9);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.setTextColor(theme::kTextDim);
            g.drawString(v, h.x + h.w - 6, h.y + h.h / 2);
        }

        if (rows == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("Empty.", list_.row(0).x + 8, list_.row(0).y + 10);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < rows; ++v) {
            drawRow(g, list_.row(v), list_.first() + v);
        }
        list_.drawFrame(g, rows);

        draw::arrowButton(g, list_.button(0, 4), true, list_.canPage(-1, rows));
        draw::arrowButton(g, list_.button(1, 4), false, list_.canPage(+1, rows));
        draw::button(g, list_.button(2, 4), "Erase", count_ > 0 || !atRoot());
        draw::button(g, list_.button(3, 4), "Share");  // open the SD over Wi-Fi (Web Browser screen)
    }

    // The ".." row is index -1 in meaning; here `row` counts it as 0 when not at root.
    int entryOf(int row) const { return atRoot() ? row : row - 1; }

    void drawRow(Gfx& g, const Rect& r, int row) {
        const int e = entryOf(row);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        if (e < 0) {  // the ".." row
            draw::icon(g, "sd", static_cast<int16_t>(r.x + 14), static_cast<int16_t>(r.y + r.h / 2 - 2), 7,
                       theme::kTextDim);
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kTextDim);
            g.drawString(".. up", r.x + 30, r.y + r.h / 2);
        } else {
            const Entry& en = entries_[e];
            g.setFont(theme::kFontBold);
            g.setTextColor(en.dir ? theme::kBlue : theme::kText);
            draw::fitted(g, en.name, r.x + 8, r.y + r.h / 2 - 6, static_cast<int16_t>(r.w - 80));
            char v[16];
            if (en.dir) snprintf(v, sizeof(v), "folder");
            else humanSize(en.size, v, sizeof(v));
            g.setFont(theme::kFontSmall);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.setTextColor(theme::kTextDim);
            g.drawString(v, r.x + r.w - 6, r.y + r.h / 2);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
        }
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    bool tapBrowse(int16_t x, int16_t y, const Rect& a) {
        list_.place(a);
        const int rows = count_ + (atRoot() ? 0 : 1);
        if (list_.button(0, 4).contains(x, y)) return list_.page(-1, rows);
        if (list_.button(1, 4).contains(x, y)) return list_.page(+1, rows);
        if (list_.button(2, 4).contains(x, y)) {
            view_ = View::Confirm;
            return true;
        }
        if (list_.button(3, 4).contains(x, y)) {  // Share: open the Web Browser screen
            openScreenTitled("Web Browser");
            return true;
        }
        const int row = list_.hit(x, y, rows);
        if (row < 0) return false;
        const int e = entryOf(row);
        if (e < 0) {  // go up
            char* slash = strrchr(path_, '/');
            if (slash && slash != path_) *slash = '\0';
            else strcpy(path_, "/");
            readDir();
            return true;
        }
        if (entries_[e].dir) {  // enter the folder
            char next[200];
            snprintf(next, sizeof(next), "%s%s%s", path_, atRoot() ? "" : "/", entries_[e].name);
            strlcpy(path_, next, sizeof(path_));
            readDir();
            return true;
        }
        return false;  // tapping a file does nothing (yet)
    }

    // ---- erase confirmation -------------------------------------------------------------------

    Rect eraseButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 100), static_cast<int16_t>(a.w - 24), 40};
    }
    Rect cancelButton(const Rect& a) const {
        return {12, static_cast<int16_t>(a.y + a.h - 52), static_cast<int16_t>(a.w - 24), 40};
    }

    void drawConfirm(Gfx& g, const Rect& a) {
        int16_t y = a.y + 20;
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kError);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString("Erase the whole card?", 12, y);
        y += 28;
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kText);
        draw::wrapped(g, "This deletes every file and folder. It cannot be undone.", 12, y,
                      static_cast<int16_t>(a.w - 24), 16);
        draw::button(g, eraseButton(a), "Yes, erase all");
        draw::button(g, cancelButton(a), "Cancel");
    }

    bool tapConfirm(int16_t x, int16_t y, const Rect& a) {
        if (eraseButton(a).contains(x, y)) {
            sdcard::eraseAll();
            strcpy(path_, "/");
            readDir();
            refreshInfo();
            view_ = View::Browse;
            return true;
        }
        if (cancelButton(a).contains(x, y)) {
            view_ = View::Browse;
            return true;
        }
        return false;
    }

    static constexpr int kMax = 64;
    Entry entries_[kMax];
    int count_ = 0;
    char path_[128] = "/";
    View view_ = View::Browse;
    ListLayout list_;
    sdcard::Info info_{};
    bool haveInfo_ = false;
    char msg_[32] = "";       // Mount feedback: "Mounting...", "Mounted", or "No answer from the card"
    uint32_t msgAt_ = 0;      // when the message was set (shown for a few seconds)
    uint32_t mountAt_ = 0;    // when to run the deferred mount (0 = none)
    bool msgOk_ = false;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::SdScreen;
MANTIS_SCREEN(SdScreen)

#endif  // MANTIS_HAS_DISPLAY
