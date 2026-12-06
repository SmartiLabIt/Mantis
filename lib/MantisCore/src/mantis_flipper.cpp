// Mantis - Flipper Zero name recognition. See mantis_flipper.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_flipper.h"

#include <cstring>

namespace mantis::flipper {

namespace {
constexpr char kPrefix[] = "Flipper";
constexpr size_t kPrefixLen = sizeof(kPrefix) - 1;  // 7
}  // namespace

bool match(const char* advName, char* unitName, size_t size) {
    if (unitName != nullptr && size > 0) unitName[0] = '\0';
    if (advName == nullptr) return false;
    if (strncmp(advName, kPrefix, kPrefixLen) != 0) return false;

    // The character after "Flipper" must end the word: the end of the name, or a separator. This
    // keeps a name such as "Flippers" from matching.
    const char* p = advName + kPrefixLen;
    if (*p != '\0' && *p != ' ' && *p != '_' && *p != '-') return false;

    while (*p == ' ' || *p == '_' || *p == '-') ++p;  // skip the separator(s) to the unit name
    if (unitName != nullptr && size > 0) {
        size_t o = 0;
        while (*p != '\0' && o < size - 1) unitName[o++] = *p++;
        unitName[o] = '\0';
    }
    return true;
}

}  // namespace mantis::flipper
