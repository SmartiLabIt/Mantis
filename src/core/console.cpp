// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "console.h"

#include <Arduino.h>

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_version.h"

namespace mantis::console {

namespace {

RawInput g_raw = nullptr;
bool g_rawOut = false;  // raw input, but one command's output is let through (runLine)

class SerialOutput : public Output {
public:
    void write(const char* text) override {
        if (g_raw == nullptr || g_rawOut) Serial.print(text);
    }
};

SerialOutput g_out;
CommandTable g_commands;
LineReader g_reader;

void cmdHelp(int argc, const char* const argv[], Output& out, void*) {
    if (argc > 1) {
        g_commands.printHelp(out, argv[1]);
        return;
    }
    out.println("Commands (type 'help <command>' for one):");
    g_commands.printHelp(out);
}

void cmdVersion(int, const char* const[], Output& out, void*) {
    out.printf("Mantis %s, built %s, board %s\r\n", MANTIS_VERSION_FULL, MANTIS_BUILD_DATE,
               hal::board().id);
}

void cmdTools(int, const char* const[], Output& out, void*) {
    out.printf("  %-12s %-10s %-24s %s\r\n", "ID", "GROUP", "TITLE", "STATE");
    for (int i = 0; i < tools::count(); ++i) {
        const Tool& t = *tools::at(i);
        out.printf("  %-12s %-10s %-24s %s\r\n", t.id(), categoryName(t.category()), t.title(),
                   tools::started(t) ? "ready" : "not on this board");
    }
}

void cmdLog(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        out.printf("log level: %s\r\n", log::levelName(log::level()));
        return;
    }
    log::Level level;
    if (!log::parseLevel(argv[1], level)) {
        out.println("usage: log [error|warn|info|debug]");
        return;
    }
    log::setLevel(level);
    out.printf("log level: %s\r\n", log::levelName(level));
}

void cmdReboot(int, const char* const[], Output& out, void*) {
    out.println("restarting...");
    hal::restart();
}

}  // namespace

void begin() {
    g_commands.add({"help", "[command]", "List the commands, or explain one", cmdHelp, nullptr});
    g_commands.add({"version", "", "Firmware version and board", cmdVersion, nullptr});
    g_commands.add({"tools", "", "The tools and whether this board can run them", cmdTools, nullptr});
    g_commands.add({"log", "[level]", "Show or set the log level: error, warn, info, debug", cmdLog, nullptr});
    g_commands.add({"reboot", "", "Restart the device", cmdReboot, nullptr});
}

void prompt() {
    if (g_raw == nullptr) Serial.print("mantis> ");
}

void setRawInput(RawInput fn) {
    const bool was = g_raw != nullptr;
    g_raw = fn;
    log::setMuted(fn != nullptr);
    if (fn == nullptr && was) {
        Serial.print("\r\n");
        prompt();
    }
}
bool rawInput() { return g_raw != nullptr; }
void writeRaw(const uint8_t* data, size_t len) { Serial.write(data, len); }
void runLine(const char* line) {
    char buf[LineReader::kMaxLength + 1];
    strlcpy(buf, line, sizeof(buf));
    g_rawOut = true;
    g_commands.dispatch(buf, g_out);
    g_rawOut = false;
}

void poll() {
    while (g_raw != nullptr && Serial.available() > 0) g_raw(static_cast<uint8_t>(Serial.read()));
    if (g_raw != nullptr) return;
    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        const size_t before = g_reader.length();
        const bool done = g_reader.feed(c);
        // Echo: serial monitors do not show what is typed.
        if (done) {
            Serial.print("\r\n");
            if (g_reader.truncated()) {
                g_out.printf("error: line longer than %u characters\r\n",
                             static_cast<unsigned>(LineReader::kMaxLength));
            } else {
                g_commands.dispatch(g_reader.line(), g_out);
            }
            prompt();
        } else if ((c == '\b' || c == 0x7F) && before > 0) {
            Serial.print("\b \b");
        } else if (g_reader.length() > before) {
            Serial.write(c);
        }
    }
}

CommandTable& commands() { return g_commands; }
Output& out() { return g_out; }

}  // namespace mantis::console
