// Host unit tests of the button debounce + auto-repeat (lib/MantisCore/src/mantis_buttons):
// pio test -e native -f test_buttons
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_buttons.h"

using mantis::buttons::Debouncer;
using mantis::buttons::kDebounceMs;
using mantis::buttons::kRepeatDelayMs;
using mantis::buttons::kRepeatRateMs;

// Button bits used by the tests (any layout works; the lib is bit-agnostic).
constexpr uint8_t UP = 1u << 0;
constexpr uint8_t DOWN = 1u << 1;
constexpr uint8_t OK = 1u << 2;

void setUp() {}
void tearDown() {}

// A press fires once, only after it has settled, and a non-repeat key does not fire again while held.
void test_single_press_fires_once() {
    Debouncer d;
    TEST_ASSERT_EQUAL_UINT8(0, d.update(OK, 0, 0));    // just pressed, not settled yet
    TEST_ASSERT_EQUAL_UINT8(0, d.update(OK, 0, 10));   // still inside the debounce window
    TEST_ASSERT_EQUAL_UINT8(OK, d.update(OK, 0, 16));  // settled -> fire
    TEST_ASSERT_EQUAL_UINT8(0, d.update(OK, 0, 200));  // held, but OK is not a repeat key
    TEST_ASSERT_EQUAL_UINT8(0, d.update(0, 0, 220));   // release is silent
}

// A quick bounce (pressed then released inside the debounce window) never fires.
void test_bounce_is_ignored() {
    Debouncer d;
    TEST_ASSERT_EQUAL_UINT8(0, d.update(DOWN, 0, 0));  // bounce on
    TEST_ASSERT_EQUAL_UINT8(0, d.update(0, 0, 5));     // bounce off, still inside the window
    TEST_ASSERT_EQUAL_UINT8(0, d.update(0, 0, 40));    // settled released -> nothing fired
}

// A held repeat key fires once, waits the long delay, then repeats at the steady rate.
void test_auto_repeat() {
    Debouncer d;
    TEST_ASSERT_EQUAL_UINT8(0, d.update(UP, UP, 0));
    TEST_ASSERT_EQUAL_UINT8(UP, d.update(UP, UP, 16));   // first fire; next due at 16 + delay
    TEST_ASSERT_EQUAL_UINT8(0, d.update(UP, UP, 300));   // still before the repeat delay
    const uint32_t firstRepeat = 16 + kRepeatDelayMs;
    TEST_ASSERT_EQUAL_UINT8(UP, d.update(UP, UP, firstRepeat + 2));   // repeats
    TEST_ASSERT_EQUAL_UINT8(0, d.update(UP, UP, firstRepeat + 20));   // before the next tick
    TEST_ASSERT_EQUAL_UINT8(UP, d.update(UP, UP, firstRepeat + 2 + kRepeatRateMs));  // next tick
}

// A key that repeats, once released and pressed again, fires a fresh press (no leftover repeat timer).
void test_repeat_resets_on_release() {
    Debouncer d;
    d.update(UP, UP, 0);
    TEST_ASSERT_EQUAL_UINT8(UP, d.update(UP, UP, 16));   // first press
    TEST_ASSERT_EQUAL_UINT8(0, d.update(0, UP, 32));     // release (settles after the window)
    TEST_ASSERT_EQUAL_UINT8(0, d.update(0, UP, 60));
    TEST_ASSERT_EQUAL_UINT8(0, d.update(UP, UP, 100));   // press again, settling
    TEST_ASSERT_EQUAL_UINT8(UP, d.update(UP, UP, 120));  // fresh press fires
    TEST_ASSERT_EQUAL_UINT8(0, d.update(UP, UP, 200));   // and the long delay restarts
}

// Two keys pressed together both report, and reset() clears all state.
void test_combo_and_reset() {
    Debouncer d;
    d.update(UP | OK, 0, 0);
    TEST_ASSERT_EQUAL_UINT8(UP | OK, d.update(UP | OK, 0, 20));
    d.reset();
    TEST_ASSERT_EQUAL_UINT8(0, d.update(UP, 0, 20));     // after reset, a held key must settle again
    TEST_ASSERT_EQUAL_UINT8(UP, d.update(UP, 0, 40));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_single_press_fires_once);
    RUN_TEST(test_bounce_is_ignored);
    RUN_TEST(test_auto_repeat);
    RUN_TEST(test_repeat_resets_on_release);
    RUN_TEST(test_combo_and_reset);
    return UNITY_END();
}
