// Mantis - 2.4 GHz activity spectrum from an nRF24L01+, for the channel-activity view.
//
// Pure C++, no hardware. The nRF24 tunes to each of its 126 channels (channel c = 2400 + c MHz, so
// 2400..2525 MHz) and reads the Received Power Detector: one bit per channel per sweep, set when a
// carrier above about -64 dBm was present. This accumulates those bits into a per-channel activity
// level that rises on a hit and fades over sweeps, so a steady carrier (Wi-Fi, BLE, a drone, a
// wireless mouse dongle) stands up as a bar while noise fades. It also maps an nRF channel to the
// overlapping 2.4 GHz Wi-Fi channel, to show where Wi-Fi sits. The host tests check it
// (test/test_nrf24). This is logic only; the SPI sweep lives in the tool (src/tools/nrf24).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::nrf24 {

constexpr int kChannels = 126;  // nRF channels 0..125 -> 2400..2525 MHz

class Spectrum {
public:
    static constexpr uint8_t kLevelMax = 255;

    void reset();

    // Replace every channel's level in one go (0..kLevelMax each). Used to ingest a spectrum snapshot
    // received whole from the other board over the link, when the radio is on the C5.
    void loadLevels(const uint8_t levels[kChannels]);

    // Record one channel's RPD result for this sweep. A hit raises the channel's level (saturating);
    // a miss leaves it to fade on the next decay(). Out-of-range channels are ignored.
    void sample(int channel, bool hit);

    // Fade every channel a step. Call once per full sweep so the view tracks recent activity; a level
    // above zero always loses at least one, so activity that stops does reach zero.
    void decay();

    uint8_t level(int channel) const;              // 0..kLevelMax, or 0 out of range
    int peakChannel() const;                       // channel with the highest level, -1 if all zero
    int activeCount(uint8_t threshold = 1) const;  // channels at or above `threshold`

    // A broadband jammer lights up most of the band at once, unlike Wi-Fi/BLE which cluster on a few
    // channels. True when at least `percent`% of the 126 channels are active above `level` - the
    // signature of broadband interference. The defaults are set so ordinary Wi-Fi/BLE traffic (a
    // handful of busy channels) does not trip it; a real jammer saturates the whole band.
    bool jammerSuspected(uint8_t level = 128, int percent = 55) const;

    // The 2.4 GHz Wi-Fi channel (1..14) whose 20 MHz band overlaps nRF channel `c`, or 0 if `c` is
    // outside the Wi-Fi band.
    static int wifiChannel(int c);

private:
    uint8_t level_[kChannels] = {};
};

}  // namespace mantis::nrf24
