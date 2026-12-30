// Mantis - keeping the new apps of an update, both boards together: what the S3 does next.
//
// Pure logic, no hardware: the S3's watch (src/tools/fwupdate/fwupdate_main.cpp) gives what it sees and
// does what this says; the host tests go through every case (test/test_otatrial).
//
// A new app starts "on trial": the bootloader goes back to the previous one at the next start unless the
// app is kept first. The S3 keeps its own once its main loop has run a while and the C5 answers with the
// same version; then it has the C5 keep its own, on trial since the C5 restarted into it. A new app that
// does not get there goes back, and takes the other board's back with it, so the two boards never stay on
// two versions:
//  - the S3 on trial, the C5 on another version and not on trial (the C5's new app went back): the S3 goes
//    back too;
//  - the S3 on trial, no answer from the C5 for the whole trial: the S3 goes back (and the C5, if it is on
//    trial, with it: told, or restarted from its EN line);
//  - the S3 kept, the C5 on trial with another version (the S3's new app went back): the C5 goes back.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::otatrial {

// What the S3 sees.
struct View {
    bool hasPeer;      // the board profile has the C5 on a link
    bool ownPending;   // the S3's running app is on trial
    uint32_t upMs;     // since the S3 started
    uint32_t watchMs;  // since the watch started (the start, or the end of an install of the C5 alone)
    bool fresh;        // the C5 just answered (its Info): the three below are its state now
    bool peerPending;  // the C5's running app is on trial
    bool sameVersion;  // the C5 runs the S3's version
};

enum class Action : uint8_t {
    Wait,        // nothing yet: ask the C5 again
    KeepOwn,     // keep the S3's new app
    GiveUpOwn,   // the S3 goes back to its previous app (and a C5 on trial with it)
    KeepPeer,    // tell the C5 to keep its new app (Keep)
    RevertPeer,  // tell the C5 to go back to its previous app (Revert)
    Done,        // both kept, or nothing to settle: the watch ends
};

// `proveMs`: how long the S3's main loop runs before its new app is kept; `trialMs`: how long the watch
// waits for the C5 before it gives up.
Action decide(const View& v, uint32_t proveMs, uint32_t trialMs);

}  // namespace mantis::otatrial
