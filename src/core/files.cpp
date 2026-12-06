// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "files.h"

#include <Arduino.h>
#include <SD.h>

#include <cstdio>

#include "core/clock.h"
#include "drivers/sdcard.h"

namespace mantis::files {

bool newPath(const char* prefix, const char* ext, char* path, size_t size) {
    if (!sdcard::mounted()) return false;
    if (!SD.exists(kFolder) && !SD.mkdir(kFolder)) return false;
    char stamp[24];
    clock::stamp(stamp, sizeof(stamp));
    snprintf(path, size, "%s/%s-%s.%s", kFolder, prefix, stamp, ext);
    // Two saves in the same second: add a number.
    for (int n = 2; SD.exists(path) && n < 100; ++n) {
        snprintf(path, size, "%s/%s-%s-%d.%s", kFolder, prefix, stamp, n, ext);
    }
    return true;
}

}  // namespace mantis::files
