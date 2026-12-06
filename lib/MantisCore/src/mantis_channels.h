// Mantis - 2.4 GHz channel congestion from the access points on each channel.
//
// Pure C++, no hardware. 2.4 GHz Wi-Fi channels are 5 MHz apart but ~20 MHz wide, so a channel
// overlaps its neighbours within about +-4. The congestion of a channel is therefore not just the
// access points on it, but also those on the overlapping channels, weighted by how close they are.
// The least-congested of the three non-overlapping channels (1, 6, 11) is the one to use. The host
// tests check it (test/test_channels).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::channels {

constexpr int kChannels24 = 13;  // channels 1..13; countByChannel[0] is channel 1

// Overlap-weighted congestion of `channel` (1..13) from the access-point count on each channel.
// Weight is 5 on the channel itself and falls by one per step away, to 0 beyond +-4.
int overlapScore24(int channel, const uint8_t* countByChannel);

// The least-congested of channels 1, 6 and 11.
int bestChannel24(const uint8_t* countByChannel);

}  // namespace mantis::channels
