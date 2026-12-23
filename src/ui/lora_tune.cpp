// Mantis - the settings one LoRa screen hands to another. See lora_tune.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "lora_tune.h"

namespace mantis::ui::loratune {

namespace {
Tune g_tune;
bool g_pending = false;
}  // namespace

void handOff(const Tune& t) {
    g_tune = t;
    g_pending = true;
}

bool take(Tune& t) {
    if (!g_pending) return false;
    g_pending = false;
    t = g_tune;
    return true;
}

}  // namespace mantis::ui::loratune
