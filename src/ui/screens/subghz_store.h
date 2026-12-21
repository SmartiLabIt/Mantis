// Mantis - save and load Sub-GHz captures to /mantis/subghz on the SD card, named by a user label.
// The edges come from / go to the CC1101 on the C5 over the link; only the S3 has the SD card, so the
// file I/O lives on the S3 (in the UI). File format: the frequency (Hz) then the edge durations (us).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <Arduino.h>
#include <SD.h>

#include <cctype>
#include <cstdio>
#include <cstring>

namespace mantis::ui::subghzstore {

inline const char* dir() { return "/mantis/subghz"; }

// Turn a user label into a safe "/mantis/subghz/<label>.sub" path (keeps alnum, dash, underscore).
inline void pathFor(const char* label, char* out, size_t sz) {
    char safe[28];
    int k = 0;
    for (const char* p = label; *p != '\0' && k < static_cast<int>(sizeof(safe)) - 1; ++p) {
        const char c = *p;
        if (isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') safe[k++] = c;
        else if (c == ' ') safe[k++] = '_';
    }
    safe[k] = '\0';
    if (k == 0) strcpy(safe, "signal");
    snprintf(out, sz, "%s/%s.sub", dir(), safe);
}

// Save a capture under `label`. Overwrites a same-named signal. Fills pathOut. False if nothing/no SD.
inline bool save(const char* label, uint32_t freqHz, const uint16_t* edges, int n, char* pathOut, size_t sz) {
    if (edges == nullptr || n <= 0) return false;
    SD.mkdir("/mantis");
    SD.mkdir(dir());
    pathFor(label, pathOut, sz);
    SD.remove(pathOut);  // overwrite cleanly if the label already exists
    File f = SD.open(pathOut, FILE_WRITE);
    if (!f) return false;
    f.print(freqHz);
    f.print('\n');
    for (int i = 0; i < n; ++i) {
        f.print(edges[i]);
        f.print(((i + 1) % 16 == 0) ? '\n' : ' ');
    }
    f.print('\n');
    f.close();
    return true;
}

// Load a saved signal: the first number is the frequency, the rest are the edge durations.
inline bool load(const char* path, uint32_t& freqHz, uint16_t* edges, int maxN, int& n) {
    File f = SD.open(path, FILE_READ);
    if (!f) return false;
    f.setTimeout(30);
    freqHz = static_cast<uint32_t>(f.parseInt());
    n = 0;
    while (f.available() && n < maxN) {
        const long v = f.parseInt();
        if (v <= 0) break;
        edges[n++] = static_cast<uint16_t>(v > 65535 ? 65535 : v);
    }
    f.close();
    return n > 0;
}

}  // namespace mantis::ui::subghzstore
