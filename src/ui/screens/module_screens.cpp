// Mantis - screens "Modules": the radio/sensor modules of the device. GPS is live (gps_screen); the
// others are placeholders that list the planned modules so the menu is ready for them. Each becomes a
// real tool when its hardware is wired. Title = function, subtitle = what it does and the chip.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include "hal/hal.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

// A planned module: always listed under Modules (requiredCaps 0), shows what it will do and that it
// is not yet wired. Replaced by the real tool once its hardware is on the board.
class ModulePlaceholder : public Screen {
public:
    const char* group() const override { return "Modules"; }
    const char* section() const override { return ""; }
    uint32_t requiredCaps() const override { return 0; }  // listed even before the hardware is wired

    void draw(Gfx& g, const Rect& area) override {
        const int16_t x = 12;
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(title(), x, static_cast<int16_t>(area.y + 14));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::wrapped(g, subtitle(), x, static_cast<int16_t>(area.y + 40),
                      static_cast<int16_t>(area.w - 2 * x), 16);
        draw::wrapped(g, about(), x, static_cast<int16_t>(area.y + 72),
                      static_cast<int16_t>(area.w - 2 * x), 17);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kWarning);
        g.drawString("Planned - not yet wired", x, static_cast<int16_t>(area.y + area.h - 44));
    }

    virtual const char* about() const { return ""; }
};

class Nrf24Module : public ModulePlaceholder {
    const char* title() const override { return "nRF24L01+"; }
    const char* subtitle() const override { return "2.4 GHz transceiver (PA+LNA)"; }
    const char* icon() const override { return "ap"; }
    uint16_t order() const override { return 110; }
    const char* about() const override {
        return "2.4 GHz channel activity and Mousejack-style tests on wireless keyboards and mice.";
    }
};

class NfcModule : public ModulePlaceholder {
    const char* title() const override { return "NFC"; }
    const char* subtitle() const override { return "Read, write, emulate tags (PN532)"; }
    const char* icon() const override { return "device"; }
    uint16_t order() const override { return 120; }
    const char* about() const override {
        return "Read, write and emulate 13.56 MHz NFC / RFID tags and cards.";
    }
};

class InfraredModule : public ModulePlaceholder {
    const char* title() const override { return "Infrared"; }
    const char* subtitle() const override { return "Capture and replay remotes (VS1838B)"; }
    const char* icon() const override { return "monitor"; }
    uint16_t order() const override { return 130; }
    const char* about() const override {
        return "Capture a remote's code at 38 kHz and replay it: TVs, air conditioners, and more.";
    }
};

class SubGhzModule : public ModulePlaceholder {
    const char* title() const override { return "Sub-GHz"; }
    const char* subtitle() const override { return "433 / 868 MHz radio (CC1101)"; }
    const char* icon() const override { return "ap"; }
    uint16_t order() const override { return 140; }
    const char* about() const override {
        return "Capture and replay Sub-GHz remotes: gates, car fobs, doorbells (OOK/FSK).";
    }
};

class LoraModule : public ModulePlaceholder {
    const char* title() const override { return "LoRa"; }
    const char* subtitle() const override { return "Long-range radio (SX1262)"; }
    const char* icon() const override { return "ap"; }
    uint16_t order() const override { return 150; }
    const char* about() const override {
        return "Long-range, low-power radio in the Sub-GHz bands (LoRa modulation).";
    }
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::InfraredModule;
using mantis::ui::LoraModule;
using mantis::ui::NfcModule;
using mantis::ui::Nrf24Module;
using mantis::ui::SubGhzModule;
MANTIS_SCREEN(Nrf24Module)
MANTIS_SCREEN(NfcModule)
MANTIS_SCREEN(InfraredModule)
MANTIS_SCREEN(SubGhzModule)
MANTIS_SCREEN(LoraModule)

#endif  // MANTIS_HAS_DISPLAY
