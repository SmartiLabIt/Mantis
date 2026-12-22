// Mantis - the planned LoRa tools, under Modules -> LoRa, each its own page. The Monitor
// (lora_monitor_screen), Sniffer (lora_sniffer_screen) and Logger (lora_logger_screen) are built; these
// list the rest of the LoRa
// roadmap (see docs/tools/lora.md) so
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

// Sniffer (lora_sniffer_screen, order 151) and Logger (lora_logger_screen, order 153) are real tools now -
// no placeholders here. The old Scan tool is folded into the Monitor (its SF sweep runs there), so there
// is no separate Scan page.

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

using mantis::ui::LoraMessaging;
using mantis::ui::LoraRange;
using mantis::ui::LoraMeshtastic;
using mantis::ui::LoraMeshCore;
using mantis::ui::LoraReticulum;
MANTIS_SCREEN(LoraMessaging)
MANTIS_SCREEN(LoraRange)
MANTIS_SCREEN(LoraMeshtastic)
MANTIS_SCREEN(LoraMeshCore)
MANTIS_SCREEN(LoraReticulum)

#endif  // MANTIS_HAS_DISPLAY
