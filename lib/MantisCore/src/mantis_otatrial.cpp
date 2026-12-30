// Mantis - keeping the new apps of an update, both boards together. See mantis_otatrial.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_otatrial.h"

namespace mantis::otatrial {

Action decide(const View& v, uint32_t proveMs, uint32_t trialMs) {
    if (!v.hasPeer) {  // the S3 alone: its new app is kept once it has run a while
        if (!v.ownPending) return Action::Done;
        return v.upMs > proveMs ? Action::KeepOwn : Action::Wait;
    }
    if (v.fresh) {
        if (v.ownPending) {
            if (v.upMs > proveMs) {
                if (v.sameVersion) return Action::KeepOwn;
                if (!v.peerPending) return Action::GiveUpOwn;  // the C5's new app went back: so does the S3's
            }
        } else if (v.peerPending) {
            return v.sameVersion ? Action::KeepPeer : Action::RevertPeer;
        } else {
            return Action::Done;  // both kept
        }
    }
    if (v.watchMs > trialMs) return v.ownPending ? Action::GiveUpOwn : Action::Done;
    return Action::Wait;
}

}  // namespace mantis::otatrial
