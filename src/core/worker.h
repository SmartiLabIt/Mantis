// Mantis - a single background task for the slow, blocking jobs the UI must not run itself.
//
// The user interface is one cooperative loop: it polls the touch screen, updates the current
// screen and redraws, all on the main task. If a screen ran a blocking job there - joining a
// Wi-Fi network, a port scan, an mDNS query, a BLE connect - the loop would stop polling the
// touch screen for the whole time, and the device would feel frozen even while it works.
//
// So those jobs run here instead, on a background task. A screen asks worker::start() to run a
// job, then each frame checks worker::busy() to draw a "working" animation (the loop keeps
// running, the touch stays live) and worker::consumeDone() to pick the result up when it is ready.
// Only one job runs at a time. While a job runs the interface ignores taps, so a second job
// cannot start and the user cannot navigate away in the middle of one.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

namespace mantis::worker {

using JobFn = void (*)();

// Run `job` on the background task. The job writes its result where the caller reads it; the
// caller must not touch that result until consumeDone() reports the job has finished. Returns
// false if a job is already running or the task could not be created.
bool start(JobFn job);

// True while a job is running.
bool busy();

// True once, the first call after a job finishes (then it resets). Use it to redraw and read the
// result the job left behind.
bool consumeDone();

}  // namespace mantis::worker
