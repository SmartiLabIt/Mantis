// Mantis - tool "ir": infrared remote control. See ir.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "ir.h"

#include <Arduino.h>

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"

namespace mantis {

namespace ir {

namespace {

int8_t g_rx = hal::kNoPin;
int8_t g_tx = hal::kNoPin;
bool g_begun = false;
uint32_t g_lastActivity = 0;
uint32_t g_bursts = 0;
bool g_lastLevel = true;  // the VS1838B OUT idles high, pulses low on an IR mark

constexpr uint32_t kActivityMs = 400;

}  // namespace

void begin() {
    g_rx = static_cast<int8_t>(hal::board().ir.rx);
    g_tx = static_cast<int8_t>(hal::board().ir.tx);
    if (g_rx == hal::kNoPin) return;
    pinMode(g_rx, INPUT_PULLUP);  // the receiver output is push-pull; the pull-up is harmless
    if (g_tx != hal::kNoPin) {
        pinMode(g_tx, OUTPUT);
        digitalWrite(g_tx, LOW);   // emitter LED off until a transmit
    }
    g_begun = true;
    MLOGI("ir", "infrared ready (rx %d, tx %d)", g_rx, g_tx);
}

void poll() {
    if (!g_begun) return;
    const bool level = digitalRead(g_rx) != 0;  // high = idle, low = an IR mark
    if (g_lastLevel && !level) {                 // falling edge: a new mark
        ++g_bursts;
        g_lastActivity = millis();
    } else if (!level) {
        g_lastActivity = millis();               // still in a mark
    }
    g_lastLevel = level;
}

bool begun() { return g_begun; }
bool activity() { return g_begun && (millis() - g_lastActivity) < kActivityMs; }
uint32_t bursts() { return g_bursts; }
int8_t rxPin() { return g_rx; }
int8_t txPin() { return g_tx; }

}  // namespace ir

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdIr(int, const char* const[], Output& out, void*) {
    if (!ir::begun()) {
        out.println("  no IR pins on this board profile");
        return;
    }
    out.printf("  IR receiver on GPIO %d, emitter on GPIO %d\r\n", ir::rxPin(), ir::txPin());
    out.printf("  %s, %lu marks seen\r\n", ir::activity() ? "signal NOW" : "idle",
               static_cast<unsigned long>(ir::bursts()));
    out.println("  point a remote at the receiver to test the wiring");
}

class IrTool : public Tool {
public:
    const char* id() const override { return "ir"; }
    const char* title() const override { return "Infrared"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapInfrared; }

    void begin(CommandTable& commands) override {
        ir::begin();
        commands.add({"ir", "", "Infrared remote: receiver activity (capture/replay coming)", cmdIr, this});
    }
    void loop() override { ir::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::IrTool;
MANTIS_TOOL(IrTool)
