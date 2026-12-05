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

}  // namespace mantis::console
