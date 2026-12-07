// Mantis - tool "totp": two-factor (TOTP) codes, like Google Authenticator, on the device.
//
// Holds a few accounts (a name and a base32 secret), saved on the device, and shows the current
// 6-digit code of each, using the real-time clock for the time. Add them from the console
// (`totp add <name> <secret>`); the screen shows the codes and the seconds left. The maths is in
// lib/MantisCore (mantis_totp), with host tests. Guide: docs/tools/totp.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::auth {

int count();
const char* name(int i);

// The current 6-digit code of account i, or -1 if the clock is not set or the secret is invalid.
int32_t code(int i);
// Seconds until the codes roll over (0..period-1), or -1 if the clock is not set.
int secondsLeft();

bool add(const char* name, const char* base32Secret);  // validates the secret; saves. False if full/invalid.
bool remove(const char* name);
void clear();

}  // namespace mantis::auth
