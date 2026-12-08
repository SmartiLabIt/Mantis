// Mantis - the background job task. See worker.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "worker.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "core/log.h"

namespace mantis::worker {

namespace {

// The jobs call the Wi-Fi, mDNS and BLE libraries, which need a generous stack. Pinned to the
// application core, the same core as the UI loop: when a job blocks (waiting on Wi-Fi, a socket or
// BLE) it yields, and the scheduler runs the UI loop, so the touch stays responsive.
constexpr uint32_t kStackBytes = 12288;

TaskHandle_t g_task = nullptr;
volatile JobFn g_job = nullptr;
volatile bool g_busy = false;
volatile bool g_done = false;

void taskFn(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);  // sleep until start() wakes us
        const JobFn job = g_job;
        if (job) job();
        g_job = nullptr;
        g_done = true;   // result is written before this: the UI reads it only after consumeDone()
        g_busy = false;
    }
}

}  // namespace

bool start(JobFn job) {
    if (job == nullptr || g_busy) return false;
    if (g_task == nullptr) {
#if defined(APP_CPU_NUM)
        const BaseType_t core = APP_CPU_NUM;  // dual-core (ESP32-S3): the core the UI loop runs on
#else
        const BaseType_t core = 0;            // single-core (ESP32-C5): the only core
#endif
        if (xTaskCreatePinnedToCore(taskFn, "mantis-work", kStackBytes, nullptr, 1, &g_task, core) !=
            pdPASS) {
            MLOGE("worker", "could not create the background task");
            g_task = nullptr;
            return false;
        }
    }
    g_done = false;
    g_job = job;
    g_busy = true;
    xTaskNotifyGive(g_task);
    return true;
}

bool busy() { return g_busy; }

bool consumeDone() {
    if (!g_done) return false;
    g_done = false;
    return true;
}

}  // namespace mantis::worker
