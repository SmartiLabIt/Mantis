// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/screen.h"

namespace mantis::ui::screens {

namespace {

constexpr int kMaxScreens = 72;  // every registered screen must fit (dropping one hides it silently)

// Function-local: safe from the constructors of other static objects.
Screen** table(int** countOut) {
    static Screen* entries[kMaxScreens];
    static int n = 0;
    *countOut = &n;
    return entries;
}

// Screens refused because the table was full. add() runs from static constructors, before the log
// works, so the UI reports this count at start.
int& droppedCount() {
    static int d = 0;
    return d;
}

}  // namespace

bool add(Screen* screen) {
    int* n;
    Screen** e = table(&n);
    if (screen == nullptr) return false;
    if (*n >= kMaxScreens) {
        ++droppedCount();
        return false;
    }
    e[(*n)++] = screen;
    return true;
}

int dropped() { return droppedCount(); }

int count() {
    int* n;
    table(&n);
    return *n;
}

Screen* at(int index) {
    int* n;
    Screen** e = table(&n);
    return (index >= 0 && index < *n) ? e[index] : nullptr;
}

}  // namespace mantis::ui::screens

#endif  // MANTIS_HAS_DISPLAY
