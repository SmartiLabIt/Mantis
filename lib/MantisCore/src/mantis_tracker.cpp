// Mantis - tracker-shadowing level. See mantis_tracker.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_tracker.h"

namespace mantis::tracker {

Level classify(const Observation& o, uint32_t nowMs, const Thresholds& t) {
    // How long it has been present (first heard to last heard), and whether it is still here.
    const uint32_t span = o.lastSeenMs >= o.firstSeenMs ? o.lastSeenMs - o.firstSeenMs : 0;
    const bool stale = nowMs >= o.lastSeenMs && nowMs - o.lastSeenMs > t.staleMs;

    // Gone now, or seen too few times to be a steady presence: just nearby.
    if (stale || o.heard < t.minHeard) return Level::Nearby;
    if (o.separated && span >= t.followMs) return Level::Following;
    if (span >= t.lingerMs) return Level::Lingering;
    return Level::Nearby;
}

int severity(Level l) { return static_cast<int>(l); }

const char* levelText(Level l) {
    switch (l) {
        case Level::Following: return "Following you?";
        case Level::Lingering: return "Lingering nearby";
        case Level::Nearby: return "Nearby";
    }
    return "";
}

bool isConcern(Level l) { return l == Level::Lingering || l == Level::Following; }

}  // namespace mantis::tracker
