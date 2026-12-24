// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "tool.h"

#include "core/log.h"
#include "hal/hal.h"

namespace mantis {

const char* categoryName(ToolCategory category) {
    switch (category) {
        case ToolCategory::System:    return "System";
        case ToolCategory::WiFi:      return "Wi-Fi";
        case ToolCategory::Bluetooth: return "Bluetooth";
        case ToolCategory::Radio:     return "Radio";
        case ToolCategory::Wired:     return "Wired";
        case ToolCategory::Sensors:   return "Sensors";
        case ToolCategory::Storage:   return "Storage";
    }
    return "?";
}

namespace tools {

namespace {

// Every tool must fit: a full table drops the ones that register last, silently but for the boot log.
constexpr int kMaxTools = 80;

struct Entry {
    Tool* tool;
    bool started;
};

// A function-local static: safe to use from the constructors of other static objects,
// whatever the order in which the files are initialised.
Entry* table(int** countOut) {
    static Entry entries[kMaxTools];
    static int n = 0;
    *countOut = &n;
    return entries;
}

int& droppedCount() {
    static int n = 0;  // a function-local static, like the table: safe during static initialisation
    return n;
}

}  // namespace

bool add(Tool* tool) {
    int* n;
    Entry* e = table(&n);
    if (tool == nullptr) return false;
    if (*n >= kMaxTools) {
        ++droppedCount();
        return false;
    }
    e[(*n)++] = {tool, false};
    return true;
}

int dropped() { return droppedCount(); }

int count() {
    int* n;
    table(&n);
    return *n;
}

Tool* at(int index) {
    int* n;
    Entry* e = table(&n);
    return (index >= 0 && index < *n) ? e[index].tool : nullptr;
}

bool available(const Tool& tool) { return hal::has(tool.requiredCaps()); }

bool started(const Tool& tool) {
    int* n;
    Entry* e = table(&n);
    for (int i = 0; i < *n; ++i) {
        if (e[i].tool == &tool) return e[i].started;
    }
    return false;
}

void beginAll(CommandTable& commands) {
    int* n;
    Entry* e = table(&n);
    if (droppedCount() > 0)
        MLOGE("tools", "%d tool(s) did not register (kMaxTools is full): raise it", droppedCount());
    for (int i = 0; i < *n; ++i) {
        Tool& t = *e[i].tool;
        if (!available(t)) {
            char missing[96];
            hal::capsToText(t.requiredCaps() & ~hal::caps(), missing, sizeof(missing));
            MLOGI("tools", "%s: not on this board (needs %s)", t.id(), missing);
            continue;
        }
        t.begin(commands);
        e[i].started = true;
        MLOGD("tools", "%s: started", t.id());
    }
}

void loopAll() {
    int* n;
    Entry* e = table(&n);
    for (int i = 0; i < *n; ++i) {
        if (e[i].started) e[i].tool->loop();
    }
}

}  // namespace tools
}  // namespace mantis
