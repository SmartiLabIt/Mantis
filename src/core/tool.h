// Mantis - tools.
//
// Every function of Mantis (system info, Wi-Fi scanner, BLE scanner...) is a Tool in its own
// folder under src/tools/. A tool states the hardware it needs; at start the firmware begins
// only the tools whose needs the board meets, and each one adds its console commands.
//
// Adding a tool: write a class derived from Tool, then put MANTIS_TOOL(ClassName); in its .cpp.
// Nothing else changes. See docs/architecture.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_cli.h"

namespace mantis {

enum class ToolCategory : uint8_t { System, WiFi, Bluetooth, Radio, Wired, Sensors, Storage };

const char* categoryName(ToolCategory category);

class Tool {
public:
    virtual ~Tool() = default;

    virtual const char* id() const = 0;      // short, lower case, unique: "sysinfo"
    virtual const char* title() const = 0;   // shown in menus: "System info"
    virtual ToolCategory category() const = 0;

    // hal::Cap bits the tool cannot work without. 0: runs on every board.
    virtual uint32_t requiredCaps() const { return 0; }

    // Called once at start, only if the board has the required capabilities.
    virtual void begin(CommandTable& commands) { (void)commands; }

    // Called at every turn of the main loop, for the tools that began. Must not block.
    virtual void loop() {}
};

namespace tools {

// Registers a tool; used by MANTIS_TOOL during static initialisation.
bool add(Tool* tool);
int count();
Tool* at(int index);
int dropped();  // tools refused because the registry was full (kMaxTools)
// True if the board has every capability the tool requires.
bool available(const Tool& tool);
// True if the tool has begun.
bool started(const Tool& tool);

// Begins the available tools, in registration order.
void beginAll(CommandTable& commands);
void loopAll();

}  // namespace tools
}  // namespace mantis

#define MANTIS_TOOL(Type)                                                                   \
    namespace {                                                                             \
    Type s_tool_instance_##Type;                                                            \
    [[maybe_unused]] const bool s_tool_registered_##Type =                                  \
        ::mantis::tools::add(&s_tool_instance_##Type);                                      \
    }
