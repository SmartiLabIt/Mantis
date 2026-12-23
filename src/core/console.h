// Mantis - serial console: reads lines from the USB serial port and runs the commands.
// The list of commands is in docs/cli.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include "mantis_cli.h"

namespace mantis::console {

// Adds the built-in commands (help, version, tools, log, reboot).
void begin();

// Reads what has arrived on the serial port; runs a command when a line is complete.
// Never blocks.
void poll();

// Prints the prompt "mantis> ".
void prompt();

CommandTable& commands();
Output& out();

// Raw input: a tool takes the serial port over (an RNode speaks KISS on it). Every byte that arrives goes
// to `fn` instead of the command line; the prompt, the echo, command output and the log are silent, and
// the tool writes with writeRaw(). setRawInput(nullptr) gives the port back (and prints the prompt).
// runLine() runs one command line with its output let through, for a tool that offers that.
using RawInput = void (*)(uint8_t b);
void setRawInput(RawInput fn);
bool rawInput();
void writeRaw(const uint8_t* data, size_t len);
void runLine(const char* line);

}  // namespace mantis::console
