// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "files.h"

#include <Arduino.h>
#include <SD.h>

#include <cstdio>

#include "core/clock.h"
#include "drivers/sdcard.h"

namespace mantis::files {

namespace {

// Fills `path` with folder/prefix-stamp.ext, adding -2, -3... if that name is already taken.
void stampedPath(const char* folder, const char* prefix, const char* ext, char* path, size_t size) {
    char stamp[24];
    clock::stamp(stamp, sizeof(stamp));
    snprintf(path, size, "%s/%s-%s.%s", folder, prefix, stamp, ext);
    for (int n = 2; SD.exists(path) && n < 100; ++n) {
        snprintf(path, size, "%s/%s-%s-%d.%s", folder, prefix, stamp, n, ext);
    }
}

}  // namespace

bool newPath(const char* prefix, const char* ext, char* path, size_t size) {
    if (!sdcard::mounted()) return false;
    if (!SD.exists(kFolder) && !SD.mkdir(kFolder)) return false;
    stampedPath(kFolder, prefix, ext, path, size);
    return true;
}

bool newPathIn(const char* subdir, const char* prefix, const char* ext, char* path, size_t size) {
    if (!sdcard::mounted()) return false;
    if (!SD.exists(kFolder) && !SD.mkdir(kFolder)) return false;
    char folder[48];
    snprintf(folder, sizeof(folder), "%s/%s", kFolder, subdir);
    if (!SD.exists(folder) && !SD.mkdir(folder)) return false;
    stampedPath(folder, prefix, ext, path, size);
    return true;
}

}  // namespace mantis::files
