// Mantis - screen "Hex view": browse the SD card and read a file in hexadecimal and ASCII.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>
#include <SD.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <cstring>

#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr int kCols = 6;        // bytes per row (6 so the hex and the ASCII gutter do not overlap at 240px)
constexpr int kRows = 13;       // rows per page
constexpr int kPage = kCols * kRows;

struct Entry {
    char name[40];
    uint32_t size;
    bool dir;
};

class HexScreen : public Screen {
public:
    const char* title() const override { return "Hex view"; }
    const char* subtitle() const override { return "A file on the card in hex"; }
    uint32_t requiredCaps() const override { return hal::CapSdCard; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Storage"; }
    const char* icon() const override { return "search"; }
    uint16_t order() const override { return 161; }  // right after SD card (160) in the Storage entry

    void enter() override {
        hex_ = false;
        strcpy(path_, "/");
        if (sdcard::mounted()) readDir();
    }

    void draw(Gfx& g, const Rect& area) override {
        if (!sdcard::mounted()) {
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("No card. Mount it in SD card.", 12, area.y + 16);
            return;
        }
        if (hex_) drawHex(g, area);
        else drawBrowse(g, area);
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        if (!sdcard::mounted()) return false;
        return hex_ ? tapHex(x, y, area) : tapBrowse(x, y, area);
    }

private:
    // ---- browse ---------------------------------------------------------------------------------

    bool atRoot() const { return strcmp(path_, "/") == 0; }

    void readDir() {
        count_ = 0;
        if (entries_ == nullptr)  // in PSRAM, on first use: the S3's internal RAM is full
            entries_ = static_cast<Entry*>(heap_caps_malloc(sizeof(Entry) * kMax, MALLOC_CAP_SPIRAM));
        if (entries_ == nullptr) return;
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

    int entryOf(int row) const { return atRoot() ? row : row - 1; }

    void drawBrowse(Gfx& g, const Rect& a) {
        list_.place(a);
        const int rows = count_ + (atRoot() ? 0 : 1);
        list_.clamp(rows);
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kText);
        draw::fitted(g, path_, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));

        if (rows == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString("Empty - tap a file to view it.", list_.row(0).x + 8, list_.row(0).y + 10);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < rows; ++v) {
            drawRow(g, list_.row(v), list_.first() + v);
        }
        list_.drawFrame(g, rows);
        draw::arrowButton(g, list_.button(0, 2), true, list_.canPage(-1, rows));
        draw::arrowButton(g, list_.button(1, 2), false, list_.canPage(+1, rows));
    }

    void drawRow(Gfx& g, const Rect& r, int row) {
        const int e = entryOf(row);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        if (e < 0) {
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kTextDim);
            g.drawString(".. up", r.x + 8, r.y + r.h / 2);
        } else {
            const Entry& en = entries_[e];
            g.setFont(theme::kFontBold);
            g.setTextColor(en.dir ? theme::kBlue : theme::kText);
            draw::fitted(g, en.name, r.x + 8, r.y + r.h / 2, static_cast<int16_t>(r.w - 70));
            char v[16];
            if (en.dir) snprintf(v, sizeof(v), "folder");
            else if (en.size >= 1024) snprintf(v, sizeof(v), "%.0f KB", en.size / 1024.0);
            else snprintf(v, sizeof(v), "%lu B", static_cast<unsigned long>(en.size));
            g.setFont(theme::kFontSmall);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.setTextColor(theme::kTextDim);
            g.drawString(v, r.x + r.w - 6, r.y + r.h / 2);
        }
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    bool tapBrowse(int16_t x, int16_t y, const Rect& a) {
        list_.place(a);
        const int rows = count_ + (atRoot() ? 0 : 1);
        if (list_.button(0, 2).contains(x, y)) return list_.page(-1, rows);
        if (list_.button(1, 2).contains(x, y)) return list_.page(+1, rows);
        const int row = list_.hit(x, y, rows);
        if (row < 0) return false;
        const int e = entryOf(row);
        if (e < 0) {
            char* slash = strrchr(path_, '/');
            if (slash && slash != path_) *slash = '\0';
            else strcpy(path_, "/");
            readDir();
            return true;
        }
        if (entries_[e].dir) {
            char next[200];
            snprintf(next, sizeof(next), "%s%s%s", path_, atRoot() ? "" : "/", entries_[e].name);
            strlcpy(path_, next, sizeof(path_));
            readDir();
            return true;
        }
        openHex(e);  // a file
        return true;
    }

    // ---- hex view -------------------------------------------------------------------------------

    void openHex(int e) {
        snprintf(filePath_, sizeof(filePath_), "%s%s%s", path_, atRoot() ? "" : "/", entries_[e].name);
        strlcpy(fileName_, entries_[e].name, sizeof(fileName_));
        fileSize_ = entries_[e].size;
        offset_ = 0;
        hex_ = true;
        readPage();
    }

    void readPage() {
        readLen_ = 0;
        File f = SD.open(filePath_);
        if (f) {
            f.seek(offset_);
            readLen_ = f.read(buf_, kPage);
            if (readLen_ < 0) readLen_ = 0;
            f.close();
        }
    }

    void drawHex(Gfx& g, const Rect& a) {
        list_.place(a);
        const Rect& h = list_.header();
        char head[64];
        snprintf(head, sizeof(head), "%s  %lu/%lu", fileName_, static_cast<unsigned long>(offset_),
                 static_cast<unsigned long>(fileSize_));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        draw::fitted(g, head, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));

        const int16_t x = 8;
        int16_t y = static_cast<int16_t>(h.y + h.h + 4);
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        for (int r = 0; r * kCols < readLen_; ++r) {
            const int base = r * kCols;
            char line[64];
            int p = snprintf(line, sizeof(line), "%04lX ", static_cast<unsigned long>(offset_ + base));
            for (int c = 0; c < kCols; ++c) {
                if (base + c < readLen_)
                    p += snprintf(line + p, sizeof(line) - p, "%02X ", buf_[base + c]);
                else
                    p += snprintf(line + p, sizeof(line) - p, "   ");
            }
            g.setTextColor(theme::kAccent);
            g.drawString(line, x, y);
            // ASCII gutter
            char asc[kCols + 1];
            for (int c = 0; c < kCols; ++c) {
                const uint8_t v = (base + c < readLen_) ? buf_[base + c] : ' ';
                asc[c] = (v >= 0x20 && v < 0x7F) ? (char)v : '.';
            }
            asc[kCols] = '\0';
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(asc, static_cast<int16_t>(a.w - 8), y);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            y += 16;
        }

        draw::arrowButton(g, list_.button(0, 3), true, offset_ > 0);
        draw::arrowButton(g, list_.button(1, 3), false, offset_ + kPage < fileSize_);
        draw::button(g, list_.button(2, 3), "Files");
    }

    bool tapHex(int16_t x, int16_t y, const Rect& a) {
        list_.place(a);
        if (list_.button(0, 3).contains(x, y)) {
            if (offset_ == 0) return false;
            offset_ = offset_ > (uint32_t)kPage ? offset_ - kPage : 0;
            readPage();
            return true;
        }
        if (list_.button(1, 3).contains(x, y)) {
            if (offset_ + kPage >= fileSize_) return false;
            offset_ += kPage;
            readPage();
            return true;
        }
        if (list_.button(2, 3).contains(x, y)) {
            hex_ = false;
            return true;
        }
        return false;
    }

    static constexpr int kMax = 64;
    Entry* entries_ = nullptr;  // kMax of them
    int count_ = 0;
    char path_[128] = "/";
    ListLayout list_;

    bool hex_ = false;
    char filePath_[200] = "";
    char fileName_[40] = "";
    uint32_t fileSize_ = 0;
    uint32_t offset_ = 0;
    int readLen_ = 0;
    uint8_t buf_[kPage];
};

// The same hex viewer, also listed under Utilities. It is self-contained (its own SD browser), so it
// works identically from either place.
class HexScreenUtil : public HexScreen {
public:
    const char* group() const override { return "Utilities"; }
    const char* section() const override { return ""; }
    uint16_t order() const override { return 20; }  // its own place in Utilities, not the Modules order
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::HexScreen;
using mantis::ui::HexScreenUtil;
MANTIS_SCREEN(HexScreen)
MANTIS_SCREEN(HexScreenUtil)

#endif  // MANTIS_HAS_DISPLAY
