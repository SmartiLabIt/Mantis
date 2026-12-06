// Mantis - tool "channels": 2.4 GHz channel congestion map. See channels.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "channels.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/tool.h"
#include "hal/hal.h"
#include "tools/wifiscan/wifiscan.h"

namespace mantis {

namespace channels {

namespace {

uint8_t g_count[kChannels24] = {};

}  // namespace

void start() { wifiscan::start(); }
void stop() { wifiscan::stop(); }
bool running() { return wifiscan::running(); }

int refresh() {
    memset(g_count, 0, sizeof(g_count));
    const int n = wifiscan::count();
    int total = 0;
    for (int i = 0; i < n; ++i) {
        const wifiscan::Network& net = wifiscan::at(i);
        if (!wifiscan::fresh(net)) continue;
        if (net.channel >= 1 && net.channel <= kChannels24) {
            if (g_count[net.channel - 1] < 255) ++g_count[net.channel - 1];
            ++total;
        }
    }
    return total;
}

uint8_t countOn(int channel) {
    return (channel >= 1 && channel <= kChannels24) ? g_count[channel - 1] : 0;
}
int score(int channel) { return overlapScore24(channel, g_count); }
int best() { return bestChannel24(g_count); }

int maxCount() {
    int m = 0;
    for (int i = 0; i < kChannels24; ++i) {
        if (g_count[i] > m) m = g_count[i];
    }
    return m;
}
int maxScore() {
    int m = 0;
    for (int c = 1; c <= kChannels24; ++c) {
        const int s = overlapScore24(c, g_count);
        if (s > m) m = s;
    }
    return m;
}

}  // namespace channels

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdChannels(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2) {
        if (equalsIgnoreCase(argv[1], "start")) {
            channels::start();
            out.println("  watching: the Wi-Fi scanner is running, 'channels' shows the map");
            return;
        }
        if (equalsIgnoreCase(argv[1], "stop")) {
            channels::stop();
            out.println("  stopped");
            return;
        }
        out.println("usage: channels [start | stop]   (no argument: show the map now)");
        return;
    }
    const int total = channels::refresh();
    out.printf("  %d access points on 2.4 GHz; best channel: %d\r\n", total, channels::best());
    for (int c = 1; c <= channels::kChannels24; ++c) {
        out.printf("  ch %-2d  %2u AP  score %-3d  %s\r\n", c, channels::countOn(c), channels::score(c),
                   c == channels::best() ? "<- freest" : "");
    }
}

class ChannelsTool : public Tool {
public:
    const char* id() const override { return "channels"; }
    const char* title() const override { return "Channels"; }
    ToolCategory category() const override { return ToolCategory::WiFi; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        commands.add({"channels", "[start | stop]", "2.4 GHz channel congestion map and best channel", cmdChannels,
                      this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::ChannelsTool;
MANTIS_TOOL(ChannelsTool)
