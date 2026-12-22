// Mantis - keep the device awake while a tool works. See keepawake.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "core/keepawake.h"

namespace mantis::keepawake {

namespace {

constexpr int kMaxHolds = 4;
const void* g_holds[kMaxHolds] = {};

}  // namespace

void hold(const void* who) {
    if (who == nullptr) return;
    for (const void* h : g_holds)
        if (h == who) return;  // already held by this caller
    for (const void*& h : g_holds)
        if (h == nullptr) {
            h = who;
            return;
        }
}

void release(const void* who) {
    for (const void*& h : g_holds)
        if (h == who) h = nullptr;
}

bool held() {
    for (const void* h : g_holds)
        if (h != nullptr) return true;
    return false;
}

}  // namespace mantis::keepawake
