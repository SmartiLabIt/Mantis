// Mantis - the update over the air on the S3<->C5 link. See mantis_otalink.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_otalink.h"

namespace mantis::otalink {

size_t fitStuffed(const uint8_t* data, size_t len, size_t budget) {
    size_t used = 0;
    size_t n = 0;
    while (n < len && n < kMaxChunk) {
        const size_t cost = (data[n] == 0x7E || data[n] == 0x7D) ? 2 : 1;
        if (used + cost > budget) break;
        used += cost;
        ++n;
    }
    return n;
}

}  // namespace mantis::otalink
