// Mantis - 2.4 GHz channel congestion. See mantis_channels.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_channels.h"

namespace mantis::channels {

int overlapScore24(int channel, const uint8_t* countByChannel) {
    if (channel < 1 || channel > kChannels24 || countByChannel == nullptr) return 0;
    int score = 0;
    for (int c = 1; c <= kChannels24; ++c) {
        int d = channel - c;
        if (d < 0) d = -d;
        const int w = 5 - d;  // 5 on the channel, down to 1 at +-4, 0 beyond
        if (w > 0) score += countByChannel[c - 1] * w;
    }
    return score;
}

int bestChannel24(const uint8_t* countByChannel) {
    const int cand[3] = {1, 6, 11};
    int best = cand[0];
    int bestScore = -1;
    for (int i = 0; i < 3; ++i) {
        const int s = overlapScore24(cand[i], countByChannel);
        if (bestScore < 0 || s < bestScore) {
            bestScore = s;
            best = cand[i];
        }
    }
    return best;
}

}  // namespace mantis::channels
