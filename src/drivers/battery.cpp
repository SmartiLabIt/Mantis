// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "battery.h"

#include <Arduino.h>

#include "hal/hal.h"

namespace mantis::battery {

namespace {

constexpr uint32_t kPeriodMs = 1000;
constexpr int kSamples = 24;
constexpr int kTrim = 4;
constexpr uint16_t kMinCellMv = 2500;  // below: no cell (an unwired pin reads near 0)
constexpr uint16_t kMaxCellMv = 4500;  // above: not a Li-ion cell, or the divider is wrong

// Voltage of a Li-ion cell at rest and its level. Approximate: cells differ.
struct Point {
    uint16_t mv;
    int8_t percent;
};
constexpr Point kCurve[] = {
    {3200, 0}, {3400, 5}, {3550, 10}, {3650, 20}, {3700, 30}, {3750, 40},
    {3800, 50}, {3850, 60}, {3920, 70}, {4000, 80}, {4100, 90}, {4200, 100},
};

Reading g_last {false, 0, -1};
uint32_t g_lastMs = 0;
bool g_sampled = false;   // at least one measurement made
bool g_measured = false;  // a cell is present and g_smooth holds its voltage
float g_smooth = 0;

}  // namespace

int8_t percentFromMillivolts(uint16_t mv) {
    if (mv <= kCurve[0].mv) return 0;
    constexpr int n = sizeof(kCurve) / sizeof(kCurve[0]);
    if (mv >= kCurve[n - 1].mv) return 100;
    for (int i = 1; i < n; ++i) {
        if (mv <= kCurve[i].mv) {
            const Point& a = kCurve[i - 1];
            const Point& b = kCurve[i];
            return static_cast<int8_t>(a.percent + (b.percent - a.percent) * (mv - a.mv) / (b.mv - a.mv));
        }
    }
    return 100;
}

Reading read() {
    const hal::BatteryPins& pins = hal::board().battery;
    if (pins.adc == hal::kNoPin) return g_last;
    const uint32_t now = millis();
    if (g_sampled && now - g_lastMs < kPeriodMs) return g_last;
    g_sampled = true;
    g_lastMs = now;

    // The analog input is noisier while the radio transmits or receives: the four highest and the
    // four lowest readings are left out, then the level is smoothed over about ten seconds.
    uint32_t v[kSamples];
    for (int i = 0; i < kSamples; ++i) v[i] = analogReadMilliVolts(pins.adc);
    for (int i = 1; i < kSamples; ++i) {  // insertion sort, 24 values
        const uint32_t x = v[i];
        int j = i - 1;
        while (j >= 0 && v[j] > x) {
            v[j + 1] = v[j];
            --j;
        }
        v[j + 1] = x;
    }
    uint32_t sum = 0;
    for (int i = kTrim; i < kSamples - kTrim; ++i) sum += v[i];
    const float mv = static_cast<float>(sum) / (kSamples - 2 * kTrim) * pins.divider;
    const uint8_t cells = pins.cells ? pins.cells : 1;

    if (mv < kMinCellMv * cells || mv > kMaxCellMv * cells) {
        g_last = {false, static_cast<uint16_t>(mv), -1};
        g_measured = false;  // start smoothing again when a cell appears
        return g_last;
    }
    g_smooth = g_measured ? g_smooth + (mv - g_smooth) * 0.1f : mv;
    g_measured = true;
    const uint16_t smooth = static_cast<uint16_t>(g_smooth + 0.5f);
    // The level shown moves only by 3 points or more: on the flat part of the curve 10 mV of
    // noise are already more than 1 %.
    const int8_t level = percentFromMillivolts(static_cast<uint16_t>(smooth / cells));
    const int8_t shown = g_last.present ? g_last.percent : -1;
    const int8_t percent = (shown < 0 || level - shown >= 3 || shown - level >= 3) ? level : shown;
    g_last = {true, smooth, percent};
    return g_last;
}

}  // namespace mantis::battery
