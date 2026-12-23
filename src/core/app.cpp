// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "app.h"

#include <Arduino.h>

#include "core/clock.h"
#include "core/console.h"
#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_version.h"
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY
#include "ui/ui.h"
#endif

namespace mantis::app {

namespace {

constexpr uint32_t kUsbWaitMs = 1500;   // time for the PC to open the USB serial port
constexpr uint32_t kHeartbeatMs = 1000;

void banner() {
    Serial.print(R"art(
  __  __             _   _
 |  \/  | __ _ _ __ | |_(_)___
 | |\/| |/ _` | '_ \| __| / __|
 | |  | | (_| | | | | |_| \__ \
 |_|  |_|\__,_|_| |_|\__|_|___/
)art");
    Serial.printf("\r\n Mantis %s - %s - SmartiLab, https://smartilab.it\r\n",
                  MANTIS_VERSION_FULL, hal::board().name);
    Serial.print(" Use only on networks and devices you own or are allowed to test.\r\n\r\n");
}

void heartbeat() {
    static uint32_t last = 0;
    static bool on = false;
    const uint32_t now = millis();
    if (now - last < (on ? 50u : kHeartbeatMs)) return;
    last = now;
    on = !on;
    hal::setLed(on);
}

}  // namespace

void begin() {
    // Room for a whole burst from the computer between two loop passes: an RNode host writes a KISS frame of
    // up to ~1 KB at once, and the default 256 bytes overflow (the rest is dropped).
    Serial.setRxBufferSize(2048);
    Serial.begin(115200);
    const uint32_t start = millis();
    while (!Serial && millis() - start < kUsbWaitMs) delay(10);

    banner();
    hal::begin();

    char caps[160];
    hal::capsToText(hal::caps(), caps, sizeof(caps));
    MLOGI("hal", "%s: %s", hal::board().id, caps);
    clock::begin();

#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY
    ui::begin();  // splash screen while the rest starts
#endif
    console::begin();
    tools::beginAll(console::commands());
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY
    ui::addCommands(console::commands());
#endif
    if (console::commands().dropped() > 0)  // a full table drops commands silently: say so
        MLOGE("app", "%d console command(s) did not fit (kMaxCommands = %d): raise it",
              console::commands().dropped(), CommandTable::kMaxCommands);
    MLOGI("app", "ready - type 'help'");
    console::prompt();
}

void loop() {
    console::poll();
    tools::loopAll();
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY
    ui::loop();
#endif
    heartbeat();
    delay(1);  // lets the idle task run (watchdog), costs nothing at this pace
}

}  // namespace mantis::app
