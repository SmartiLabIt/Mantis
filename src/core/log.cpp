// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "log.h"

#include <Arduino.h>

#include <cstdarg>
#include <cstdio>

#include "mantis_cli.h"

namespace mantis::log {

namespace {
Level g_level = Level::Info;
bool g_muted = false;
}

void setLevel(Level level) { g_level = level; }
void setMuted(bool muted) { g_muted = muted; }
Level level() { return g_level; }

const char* levelName(Level level) {
    switch (level) {
        case Level::Error: return "error";
        case Level::Warn:  return "warn";
        case Level::Info:  return "info";
        case Level::Debug: return "debug";
    }
    return "?";
}

bool parseLevel(const char* text, Level& level) {
    static const Level kAll[] = {Level::Error, Level::Warn, Level::Info, Level::Debug};
    for (Level l : kAll) {
        const char* name = levelName(l);
        if (equalsIgnoreCase(text, name) || (text[0] != '\0' && text[1] == '\0' && (text[0] | 0x20) == name[0])) {
            level = l;
            return true;
        }
    }
    return false;
}

void write(Level level, const char* tag, const char* fmt, ...) {
    if (g_muted || static_cast<uint8_t>(level) > static_cast<uint8_t>(g_level)) return;
    static const char kLetter[] = {'E', 'W', 'I', 'D'};
    char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    const unsigned long ms = millis();
    Serial.printf("[%6lu.%03lu] %c %s: %s\r\n", ms / 1000, ms % 1000,
                  kLetter[static_cast<uint8_t>(level)], tag, msg);
}

}  // namespace mantis::log
