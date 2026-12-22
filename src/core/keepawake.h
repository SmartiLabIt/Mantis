// Mantis - keep the device awake while a tool does long work nobody watches (a logger on a walk).
//
// The UI stands the device by after the auto-off time with no touch, and a stand-by stops everything.
// A tool that must keep running calls hold() when it starts and release() when it stops; while any hold
// is in place the UI does not stand by. A tool uses this without depending on the UI (it works on boards
// with no display too, where nothing stands by).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

namespace mantis::keepawake {

void hold(const void* who);     // who: any address unique to the caller; holding twice counts once
void release(const void* who);
bool held();                    // at least one hold is in place

}  // namespace mantis::keepawake
