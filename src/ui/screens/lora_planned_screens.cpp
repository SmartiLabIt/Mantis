// Mantis - the planned LoRa tools, under Modules -> LoRa, each its own page. Only the Monitor
// (lora_monitor_screen) is built; these list the rest of the LoRa roadmap (see docs/tools/lora.md) so
// the menu shows the whole set and each becomes a real tool in turn. Receive-only tools come first, then
// own-device two-way, then the mesh stacks. Responsible use: own mesh + passive detect; respect the
// 868 duty cycle; no jamming, flooding or spoofing.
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

// A planned LoRa tool: listed under Modules -> LoRa wherever the LoRa radio is present, its own page
// saying what it will do and that it is not built yet. Replaced by the real tool when it is written.
class LoraPlanned : public Screen {
public:
    const char* group() const override { return "Modules"; }
    const char* section() const override { return "LoRa"; }
    const char* icon() const override { return "ap"; }
    uint32_t requiredCaps() const override { return hal::CapLora; }

    void draw(Gfx& g, const Rect& area) override {
        const int16_t x = 12;
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(title(), x, static_cast<int16_t>(area.y + 14));
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::wrapped(g, about(), x, static_cast<int16_t>(area.y + 44),
                      static_cast<int16_t>(area.w - 2 * x), 17);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kWarning);
        g.drawString("Planned - not yet built", x, static_cast<int16_t>(area.y + area.h - 44));
    }

    virtual const char* about() const { return ""; }
};

class LoraSniffer : public LoraPlanned {
    const char* title() const override { return "Sniffer"; }
    const char* subtitle() const override { return "Capture LoRa frames to SD"; }
    uint16_t order() const override { return 151; }
    const char* about() const override {
        return "Capture whole LoRa frames (length, RSSI, SNR, coding rate, payload) and log them to the "
               "SD card, at a chosen or swept spreading factor and bandwidth.";
    }
};

class LoraScan : public LoraPlanned {
    const char* title() const override { return "Scan"; }
    const char* subtitle() const override { return "Find the active channel"; }
    uint16_t order() const override { return 152; }
    const char* about() const override {
        return "Sweep the EU868, 915 and 433 channels and the common presets, reading RSSI, to find "
               "which band and preset is carrying traffic.";
    }
};

class LoraLogger : public LoraPlanned {
    const char* title() const override { return "Logger"; }
    const char* subtitle() const override { return "Log activity with GPS"; }
    uint16_t order() const override { return 153; }
    const char* about() const override {
        return "Log the activity and any frames with the GPS fix to an SD CSV - the wardriving model "
               "applied to the 868 band.";
    }
};

class LoraMessaging : public LoraPlanned {
    const char* title() const override { return "Messaging"; }
    const char* subtitle() const override { return "Mantis to Mantis text"; }
    uint16_t order() const override { return 154; }
    const char* about() const override {
        return "Short text between two Mantis units on a private channel, off-grid. Your own devices "
               "only; transmits within the 868 duty-cycle limit.";
    }
};

class LoraRange : public LoraPlanned {
    const char* title() const override { return "Range test"; }
    const char* subtitle() const override { return "RSSI/SNR vs distance"; }
    uint16_t order() const override { return 155; }
    const char* about() const override {
        return "Ping and echo between two Mantis units, showing the RSSI and SNR against distance - a "
               "field range tool. Your own devices only.";
    }
};

class LoraMeshtastic : public LoraPlanned {
    const char* title() const override { return "Meshtastic"; }
    const char* subtitle() const override { return "Detect and message"; }
    uint16_t order() const override { return 156; }
    const char* about() const override {
        return "List the Meshtastic nodes heard (passive), and on your own channel send and receive "
               "text and read the node database.";
    }
};

class LoraMeshCore : public LoraPlanned {
    const char* title() const override { return "MeshCore"; }
    const char* subtitle() const override { return "Detect and join"; }
    uint16_t order() const override { return 157; }
    const char* about() const override {
        return "Detect MeshCore adverts and packets (passive), and take part on your own MeshCore "
               "network.";
    }
};

class LoraReticulum : public LoraPlanned {
    const char* title() const override { return "Reticulum"; }
    const char* subtitle() const override { return "RNode interface (RNS)"; }
    uint16_t order() const override { return 158; }
    const char* about() const override {
        return "Act as an RNode-compatible LoRa interface so a host running Reticulum (RNS) uses Mantis "
               "as its radio, and detect Reticulum LoRa traffic.";
    }
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::LoraSniffer;
using mantis::ui::LoraScan;
using mantis::ui::LoraLogger;
using mantis::ui::LoraMessaging;
using mantis::ui::LoraRange;
using mantis::ui::LoraMeshtastic;
using mantis::ui::LoraMeshCore;
using mantis::ui::LoraReticulum;
MANTIS_SCREEN(LoraSniffer)
MANTIS_SCREEN(LoraScan)
MANTIS_SCREEN(LoraLogger)
MANTIS_SCREEN(LoraMessaging)
MANTIS_SCREEN(LoraRange)
MANTIS_SCREEN(LoraMeshtastic)
MANTIS_SCREEN(LoraMeshCore)
MANTIS_SCREEN(LoraReticulum)

#endif  // MANTIS_HAS_DISPLAY
