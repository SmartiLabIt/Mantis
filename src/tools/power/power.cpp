// Mantis - tool "power": the battery.
// Command: battery. Guide: docs/tools/power.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>

#include "core/log.h"
#include "core/tool.h"
#include "drivers/battery.h"
#include "hal/hal.h"

namespace mantis {

namespace {

enum class Pull { None, Up, Down };

void setPull(int pin, Pull pull) {
    const auto g = static_cast<gpio_num_t>(pin);
    const bool rtc = rtc_gpio_is_valid_gpio(g);  // as an analog input the pad is an RTC pad
    gpio_pullup_dis(g);
    gpio_pulldown_dis(g);
    if (rtc) {
        rtc_gpio_pullup_dis(g);
        rtc_gpio_pulldown_dis(g);
    }
    if (pull == Pull::Up) {
        gpio_pullup_en(g);
        if (rtc) rtc_gpio_pullup_en(g);
    } else if (pull == Pull::Down) {
        gpio_pulldown_en(g);
        if (rtc) rtc_gpio_pulldown_en(g);
    }
}

uint32_t readPin(int pin) {
    uint32_t sum = 0;
    for (int i = 0; i < 16; ++i) sum += analogReadMilliVolts(pin);
    return sum / 16;
}

// Pulls the pin one way for a moment, lets it go, and reads where it settles.
uint32_t settleAfter(int pin, Pull pull) {
    setPull(pin, pull);
    delay(60);
    setPull(pin, Pull::None);
    delay(300);  // through the divider (50 kOhm) a 100 nF capacitor settles in about 25 ms
    return readPin(pin);
}

// A pin wired to the divider settles at the same voltage whichever way it was pulled; a pin wired
// to nothing stays where it was left. The internal pull-up (about 45 kOhm to 3.3 V) also tells a
// short to GND and a missing battery apart.
void batteryTest(Output& out) {
    const hal::BatteryPins& p = hal::board().battery;
    const int pin = p.adc;
    const uint32_t afterDown = settleAfter(pin, Pull::Down);
    const uint32_t afterUp = settleAfter(pin, Pull::Up);
    setPull(pin, Pull::Up);
    delay(60);
    const uint32_t withUp = readPin(pin);
    delay(1500);  // a capacitor much larger than 100 nF would still be charging
    const uint32_t withUpLong = readPin(pin);
    setPull(pin, Pull::None);
    delay(300);  // let the capacitor settle back, or the next battery reading is too high
    out.printf("  GPIO %d after a pull down  %4lu mV\r\n", pin, static_cast<unsigned long>(afterDown));
    out.printf("  GPIO %d after a pull up    %4lu mV\r\n", pin, static_cast<unsigned long>(afterUp));
    out.printf("  GPIO %d with the pull-up   %4lu mV, after 1.5 s %lu mV\r\n", pin, static_cast<unsigned long>(withUp),
               static_cast<unsigned long>(withUpLong));
    if (withUpLong > withUp + 100) {
        out.println("  -> The voltage keeps rising: the capacitor on GPIO 1 is much larger than 100 nF.");
    }
    const uint32_t diff = afterUp > afterDown ? afterUp - afterDown : afterDown - afterUp;
    const uint32_t settled = (afterUp + afterDown) / 2;
    if (withUp < 300) {
        out.println("  -> GPIO 1 is tied to GND: a wire, the capacitor or a resistor shorts it to ground.");
    } else if (diff > 300) {
        out.println("  -> GPIO 1 is not connected to the divider: the wire to GPIO 1 has no contact.");
    } else if (settled < 150) {
        out.println("  -> GPIO 1 reaches the divider, but the + of the cells does not reach the upper resistor.");
    } else if (settled > 2900) {
        out.println("  -> Too high: the lower resistor (to GND) is missing, or the cells are in series.");
    } else {
        out.printf("  -> The divider answers: battery %.2f V.\r\n", settled * p.divider / 1000.0);
        // How far the pull-up moves the pin tells the resistance of the divider (two equal
        // resistors R look like R/2 to the pin). Only a rough class: the internal pull-up varies
        // a lot from chip to chip. With 45 kOhm: 10 kOhm moves the pin ~135 mV, 100 kOhm ~700 mV.
        const int32_t shift = static_cast<int32_t>(withUp) - static_cast<int32_t>(settled);
        if (withUpLong > withUp + 100) {
            // A big capacitor hides the resistors: no estimate.
        } else if (shift < 100) {
            out.println("  -> Divider resistors: a few kOhm or less each, not 100 kOhm: they drain the cells "
                        "all the time, even with Mantis off. Use 100 kOhm.");
        } else if (shift < 350) {
            out.println("  -> Divider resistors: around 10 kOhm each: it works, but drains the cells more than "
                        "needed. 100 kOhm advised.");
        } else {
            out.println("  -> Divider resistors: tens of kOhm or more each, as advised: fine.");
        }
    }
}

void cmdBattery(int argc, const char* const argv[], Output& out, void*) {
    if (argc > 1 && equalsIgnoreCase(argv[1], "test")) {
        batteryTest(out);
        return;
    }
    const hal::BatteryPins& p = hal::board().battery;
    const battery::Reading r = battery::read();
    if (r.present) {
        out.printf("  %-10s %.2f V\r\n", "Voltage", r.millivolts / 1000.0);
        out.printf("  %-10s %d%% (estimated from the voltage)\r\n", "Level", r.percent);
    } else {
        out.printf("  %-10s not found: %.2f V measured\r\n", "Battery", r.millivolts / 1000.0);
        out.println("  Check the divider (two equal resistors) and that the battery is connected.");
    }
    out.printf("  %-10s GPIO %d at %.2f V, divider x%.1f, %u cell%s in series\r\n", "Input", p.adc,
               r.millivolts / 1000.0 / p.divider, p.divider, p.cells, p.cells == 1 ? "" : "s");
}

class PowerTool : public Tool {
public:
    const char* id() const override { return "power"; }
    const char* title() const override { return "Battery"; }
    ToolCategory category() const override { return ToolCategory::System; }
    uint32_t requiredCaps() const override { return hal::CapBattery; }

    void begin(CommandTable& commands) override {
        commands.add({"battery", "[test]", "Battery voltage and level; test checks the divider wiring",
                      cmdBattery, this});
        const battery::Reading r = battery::read();
        if (r.present) {
            MLOGI("power", "battery %.2f V, %d%%", r.millivolts / 1000.0, r.percent);
        } else {
            MLOGI("power", "no battery found on GPIO %d", hal::board().battery.adc);
        }
    }
};

}  // namespace

}  // namespace mantis

using mantis::PowerTool;
MANTIS_TOOL(PowerTool)
