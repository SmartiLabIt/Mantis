// Mantis - log on the serial console.
//
//   MLOGI("wifi", "found %d networks", n);   ->   [   12.345] I wifi: found 7 networks
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::log {

enum class Level : uint8_t { Error = 0, Warn = 1, Info = 2, Debug = 3 };

void setLevel(Level level);
Level level();
const char* levelName(Level level);
// Parses "error", "warn", "info", "debug" (or the first letter). False if not recognised.
bool parseLevel(const char* text, Level& level);

void write(Level level, const char* tag, const char* fmt, ...) __attribute__((format(printf, 3, 4)));

// While muted nothing is written: the serial port carries something else (the console's raw input).
void setMuted(bool muted);

}  // namespace mantis::log

#define MLOGE(tag, ...) ::mantis::log::write(::mantis::log::Level::Error, tag, __VA_ARGS__)
#define MLOGW(tag, ...) ::mantis::log::write(::mantis::log::Level::Warn, tag, __VA_ARGS__)
#define MLOGI(tag, ...) ::mantis::log::write(::mantis::log::Level::Info, tag, __VA_ARGS__)
#define MLOGD(tag, ...) ::mantis::log::write(::mantis::log::Level::Debug, tag, __VA_ARGS__)
