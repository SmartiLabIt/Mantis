// Mantis - screen "Saved signals": browse the Sub-GHz captures saved to /mantis/subghz, and replay or
// delete them. Replay streams the saved edges to the CC1101 on the C5 over the link, then transmits.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>
#include <SD.h>

#include <cstdio>
#include <cstring>

#include "core/psram.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/subghz/subghz.h"  // kMaxEdges
#include "tools/link/link.h"  // c5::sendSubghzCap / subghzReplay - the CC1101 is on the C5
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

#include "subghz_store.h"

namespace mantis::ui {

namespace {

class SubghzSavedScreen : public Screen {
public:
    const char* title() const override { return "Saved signals"; }
    const char* subtitle() const override { return "Replay a saved remote"; }
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "Sub-GHz"; }
    const char* icon() const override { return "sd"; }
    uint32_t requiredCaps() const override { return hal::CapSubghz | hal::CapSdCard; }
    uint16_t order() const override { return 142; }  // after Read / Replay and Frequency scan

    void enter() override {
        selected_ = -1;
        message_[0] = '\0';
        rescan();
    }

    bool update() override {
        if (message_[0] != '\0' && millis() - messageAt_ > 2500) {
            message_[0] = '\0';
            return true;
        }
        return false;
    }

    void draw(Gfx& g, const Rect& a) override {
        list_.place(a);
        list_.clamp(count_);

        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        if (message_[0] != '\0') {
            g.setTextColor(theme::kAccent);
            draw::fitted(g, message_, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
        } else {
            g.setTextColor(theme::kText);
            g.drawString("Saved signals", h.x + 8, h.y + h.h / 2);
        }

        if (count_ == 0) {
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.drawString(sdcard::mounted() ? "None saved yet." : "No SD card.",
                         list_.row(0).x + 8, list_.row(0).y + 10);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < count_; ++v) {
            const Rect r = list_.row(v);
            const int idx = list_.first() + v;
            if (idx == selected_)
                g.fillRoundRect(r.x + 4, r.y + 2, r.w - 8, r.h - 4, 5, theme::kPanelSel);
            char disp[40];
            strlcpy(disp, names_[idx], sizeof(disp));
            if (char* dot = strstr(disp, ".sub")) *dot = '\0';
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kText);
            g.setTextDatum(lgfx::textdatum_t::middle_left);
            draw::fitted(g, disp, r.x + 10, r.y + r.h / 2, static_cast<int16_t>(r.w - 20));
            g.drawFastHLine(r.x + 6, static_cast<int16_t>(r.y + r.h - 1), r.w - 12, theme::kSeparator);
        }
        list_.drawFrame(g, count_);

        const bool has = selected_ >= 0 && selected_ < count_;
        draw::arrowButton(g, list_.button(0, 4), true, list_.canPage(-1, count_));
        draw::arrowButton(g, list_.button(1, 4), false, list_.canPage(+1, count_));
        draw::button(g, list_.button(2, 4), "Replay", has);
        draw::button(g, list_.button(3, 4), "Delete", has);
    }

    bool tap(int16_t x, int16_t y, const Rect& a) override {
        list_.place(a);
        if (list_.button(0, 4).contains(x, y)) return list_.page(-1, count_);
        if (list_.button(1, 4).contains(x, y)) return list_.page(+1, count_);
        if (list_.button(2, 4).contains(x, y) && selected_ >= 0 && selected_ < count_) {
            replaySelected();
            return true;
        }
        if (list_.button(3, 4).contains(x, y) && selected_ >= 0 && selected_ < count_) {
            deleteSelected();
            return true;
        }
        const int row = list_.hit(x, y, count_);
        if (row >= 0 && row < count_) {
            selected_ = row;  // tap a row to select it, then Replay or Delete
            return true;
        }
        return false;
    }

private:
    void rescan() {
        count_ = 0;
        if (sdcard::mounted()) {
            File d = SD.open(subghzstore::dir());
            if (d && d.isDirectory()) {
                for (File f = d.openNextFile(); f && count_ < kMax; f = d.openNextFile()) {
                    const char* fn = f.name();
                    const char* slash = strrchr(fn, '/');
                    const char* base = slash ? slash + 1 : fn;
                    if (!f.isDirectory() && strstr(base, ".sub") != nullptr)
                        strlcpy(names_[count_++], base, sizeof(names_[0]));
                    f.close();
                }
            }
            if (d) d.close();
        }
        list_.reset();
    }

    void replaySelected() {
        char path[80];
        snprintf(path, sizeof(path), "%s/%s", subghzstore::dir(), names_[selected_]);
        static PsramArray<uint16_t, subghztool::kMaxEdges> edges;  // in PSRAM (core/psram.h)
        uint32_t freq = 0;
        int n = 0;
        if (subghzstore::load(path, freq, edges.data(), subghztool::kMaxEdges, n) && n > 0) {
            c5::subghzSetFreq(freq);
            c5::sendSubghzCap(edges.data(), n);  // stream the edges into the C5's capture buffer...
            c5::subghzReplay();           // ...then transmit them (commands run in order on the C5)
            char disp[40];
            strlcpy(disp, names_[selected_], sizeof(disp));
            if (char* dot = strstr(disp, ".sub")) *dot = '\0';
            snprintf(message_, sizeof(message_), "Sent %s", disp);
        } else {
            snprintf(message_, sizeof(message_), "Could not read it");
        }
        messageAt_ = millis();
    }

    void deleteSelected() {
        char path[80];
        snprintf(path, sizeof(path), "%s/%s", subghzstore::dir(), names_[selected_]);
        SD.remove(path);
        snprintf(message_, sizeof(message_), "Deleted");
        messageAt_ = millis();
        selected_ = -1;
        rescan();
    }

    static constexpr int kMax = 48;
    ListLayout list_;
    char names_[kMax][40];
    int count_ = 0;
    int selected_ = -1;
    char message_[40] = "";
    uint32_t messageAt_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::SubghzSavedScreen;
MANTIS_SCREEN(SubghzSavedScreen)

#endif  // MANTIS_HAS_DISPLAY
