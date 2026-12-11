// Mantis - where the tools save their files on the SD card.
//
// Everything goes into the folder /mantis of the card, named after the tool and the time:
// /mantis/wifi-20261205-213407.csv. Before the time is set, the name carries the seconds since
// start instead: /mantis/wifi-boot-123.csv.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>

namespace mantis::files {

constexpr const char* kFolder = "/mantis";

// Writes a new file name into `path`, creating the folder if needed. False if no card is mounted.
bool newPath(const char* prefix, const char* ext, char* path, size_t size);

// Same, but inside a named subfolder of /mantis, for a tool that saves many files: subdir "nfc" gives
// /mantis/nfc/prefix-stamp.ext. Creates both folders. False if no card is mounted.
bool newPathIn(const char* subdir, const char* prefix, const char* ext, char* path, size_t size);

}  // namespace mantis::files
