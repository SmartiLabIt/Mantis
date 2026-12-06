// Mantis - tool "i2c": what answers on the I2C bus.
// Command: i2c. Guide: docs/tools/i2c.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <Arduino.h>

#include "core/tool.h"
#include "drivers/i2c.h"
#include "hal/hal.h"

namespace mantis {

namespace {

void cmdI2c(int, const char* const[], Output& out, void*) {
    const hal::I2cPins& p = hal::board().i2c;
    out.printf("  Bus SDA %d, SCL %d\r\n", p.sda, p.scl);
    uint8_t found[112];
    const int n = i2c::scan(found, sizeof(found));
    for (int i = 0; i < n; ++i) {
        const char* name = i2c::knownDevice(found[i]);
        out.printf("  0x%02X  %s\r\n", found[i], name[0] ? name : "unknown device");
    }
    if (n == 0) out.println("  no device answers: check SDA, SCL, power and GND");
    else out.printf("  %d device%s\r\n", n, n == 1 ? "" : "s");
}

class I2cTool : public Tool {
public:
    const char* id() const override { return "i2c"; }
    const char* title() const override { return "I2C bus"; }
    ToolCategory category() const override { return ToolCategory::System; }
    uint32_t requiredCaps() const override { return hal::CapI2c; }

    void begin(CommandTable& commands) override {
        commands.add({"i2c", "", "List the devices on the I2C bus", cmdI2c, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::I2cTool;
MANTIS_TOOL(I2cTool)
