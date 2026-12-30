// Host unit tests of keeping the new apps of an update (lib/MantisCore/src/mantis_otatrial):
// pio test -e native -f test_otatrial
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include "mantis_otatrial.h"

using mantis::otatrial::Action;
using mantis::otatrial::decide;
using mantis::otatrial::View;

void setUp() {}
void tearDown() {}

constexpr uint32_t kProve = 10000;
constexpr uint32_t kTrial = 120000;

static View view(bool ownPending, uint32_t upMs, bool fresh, bool peerPending, bool same) {
    View v{};
    v.hasPeer = true;
    v.ownPending = ownPending;
    v.upMs = upMs;
    v.watchMs = upMs;
    v.fresh = fresh;
    v.peerPending = peerPending;
    v.sameVersion = same;
    return v;
}

static void expect(Action want, const View& v) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(want), static_cast<int>(decide(v, kProve, kTrial)));
}

// Both new, the C5 back with the same version: the S3 keeps its own once it has run a while, then the C5's.
void test_both_new_kept_in_turn() {
    expect(Action::Wait, view(true, 3000, true, true, true));       // too early
    expect(Action::KeepOwn, view(true, 11000, true, true, true));
    expect(Action::KeepPeer, view(false, 13000, true, true, true));  // the next answer: the C5 still on trial
    expect(Action::Done, view(false, 15000, true, false, true));     // kept
}

// Only the S3 was updated: the C5 runs the same version, kept long ago.
void test_s3_alone_updated() {
    expect(Action::KeepOwn, view(true, 10500, true, false, true));
    expect(Action::Done, view(false, 12500, true, false, true));
}

// The C5's new app went back (it crashed at its start): the S3's new app follows it.
void test_c5_went_back_s3_follows() {
    expect(Action::Wait, view(true, 5000, true, false, false));  // not before the main loop has run
    expect(Action::GiveUpOwn, view(true, 10500, true, false, false));
}

// The S3's new app went back (the bootloader started the previous one): the C5's, on trial, goes back too.
void test_s3_went_back_c5_follows() {
    expect(Action::RevertPeer, view(false, 4000, true, true, false));
}

// A C5 on trial with the S3's version, after an install of the C5 alone: kept.
void test_c5_alone_updated() { expect(Action::KeepPeer, view(false, 600000, true, true, true)); }

// The C5 never answers: the S3 on trial goes back at the end of the trial; a kept S3 just stops watching.
void test_no_answer() {
    expect(Action::Wait, view(true, 60000, false, false, false));
    expect(Action::GiveUpOwn, view(true, kTrial + 1, false, false, false));
    expect(Action::Wait, view(false, 60000, false, false, false));
    expect(Action::Done, view(false, kTrial + 1, false, false, false));
}

// Between two answers nothing is decided on old news.
void test_no_fresh_answer_waits() {
    expect(Action::Wait, view(true, 30000, false, true, true));
    expect(Action::Wait, view(false, 30000, false, true, false));
}

// Both on trial with different versions (no install makes it, but the watch must not keep either): the S3
// waits for the end of the trial, then goes back; the C5 goes back with it.
void test_both_on_trial_different() {
    expect(Action::Wait, view(true, 30000, true, true, false));
    expect(Action::GiveUpOwn, view(true, kTrial + 1, true, true, false));
}

// No second board on the profile: the S3 keeps its new app once it has run a while.
void test_no_peer() {
    View v{};
    v.ownPending = true;
    v.upMs = v.watchMs = 5000;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::Wait), static_cast<int>(decide(v, kProve, kTrial)));
    v.upMs = v.watchMs = 10500;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::KeepOwn), static_cast<int>(decide(v, kProve, kTrial)));
    v.ownPending = false;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::Done), static_cast<int>(decide(v, kProve, kTrial)));
}

// The watch restarted after an install of the C5 alone: the time counts from then, not from the start.
void test_watch_restarted() {
    View v = view(false, 900000, false, false, false);
    v.watchMs = 5000;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Action::Wait), static_cast<int>(decide(v, kProve, kTrial)));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_both_new_kept_in_turn);
    RUN_TEST(test_s3_alone_updated);
    RUN_TEST(test_c5_went_back_s3_follows);
    RUN_TEST(test_s3_went_back_c5_follows);
    RUN_TEST(test_c5_alone_updated);
    RUN_TEST(test_no_answer);
    RUN_TEST(test_no_fresh_answer_waits);
    RUN_TEST(test_both_on_trial_different);
    RUN_TEST(test_no_peer);
    RUN_TEST(test_watch_restarted);
    return UNITY_END();
}
