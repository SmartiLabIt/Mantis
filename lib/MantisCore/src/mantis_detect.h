// Mantis - detection of Wi-Fi attacks from the frames the monitor receives.
//
// Pure C++, no hardware: the monitor feeds it, the host tests check it (test/test_detect).
//
//  - Deauth flood: many deauthentication or disassociation frames on a channel. A client leaving
//    sends one or two; an attack sends tens or hundreds a second.
//  - Evil twin: the same network name announced both open and protected, by different access
//    points: a fake copy of a known network, without its password.
//  - Karma: one access point announcing itself under several network names: it answers to any
//    name a phone asks for.
//  - Beacon flood: tens of new access points within seconds: fake networks broadcast in bulk.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::detect {

enum class Kind : uint8_t { Deauth, EvilTwin, Karma, BeaconFlood };

struct Finding {
    Kind kind;
    uint8_t channel;
    uint8_t mac[6];    // Deauth: sender. EvilTwin: the open one. Karma: the access point.
    uint8_t mac2[6];   // Deauth: target (FF:FF:FF:FF:FF:FF: everyone). EvilTwin: the protected one.
    char ssid[33];
    uint32_t count;    // Deauth: frames/s. Karma: names. BeaconFlood: new access points.
};

struct Limits {
    uint32_t deauthMinFrames = 5;     // in one watch of a channel...
    uint32_t deauthMinRate = 10;      // ...and at least this many per second
    uint32_t deauthGapMs = 10000;     // one finding per channel in this time at most
    uint32_t twinGapMs = 60000;       // the same evil twin is told once in this time
    uint32_t apStaleMs = 60000;       // an access point not heard for longer is not compared
    uint8_t karmaNames = 4;           // names that make an access point a karma one
    uint32_t learningMs = 30000;      // at the start every network is new: no flood check
    uint32_t floodWindowMs = 10000;
    uint32_t floodNewAps = 30;        // new access points in one window
};

class Detector {
public:
    static constexpr int kMaxChannels = 64;
    static constexpr int kMaxAps = 96;
    using Sink = void (*)(const Finding& finding, void* context);

    Detector(Sink sink, void* context, const Limits& limits = Limits());

    // Start of monitoring: forgets everything.
    void reset(uint32_t nowMs);

    // A deauthentication or disassociation frame, on the channel with this index.
    void deauthFrame(int channelIndex, uint8_t channel, const uint8_t* src, const uint8_t* dst);
    // The channel was watched for `ms` (a hop, or a second when the monitor stays on it).
    void channelWatched(int channelIndex, uint32_t ms, uint32_t nowMs);
    // A beacon or a probe response. `ssid` empty for a hidden network.
    void accessPoint(const uint8_t* bssid, const char* ssid, bool protectedNet, uint8_t channel, uint32_t nowMs);
    // Called regularly: closes the beacon flood windows.
    void tick(uint32_t nowMs);

    int accessPoints() const { return apCount_; }

private:
    struct Ap {
        uint8_t bssid[6];
        char ssid[33];
        bool protectedNet;
        uint8_t channel;
        uint32_t lastSeen;
        uint32_t names[4];
        uint8_t nameCount;
        bool karmaTold;
    };
    struct Twin {
        uint32_t name;
        uint32_t at;
        bool used;
    };
    struct Channel {
        uint8_t number;
        uint32_t frames;
        uint8_t src[6];
        uint8_t dst[6];
        uint32_t toldAt;
        bool told;
    };

    Ap* find(const uint8_t* bssid);
    Ap* add(const uint8_t* bssid, uint32_t nowMs);
    void checkTwin(const Ap& ap, uint32_t nowMs);
    void emit(const Finding& f);

    Sink sink_;
    void* context_;
    Limits limits_;
    Channel channels_[kMaxChannels];
    Ap aps_[kMaxAps];
    int apCount_ = 0;
    Twin twins_[8];
    uint32_t startedAt_ = 0;
    uint32_t windowStart_ = 0;
    uint32_t newAps_ = 0;
    uint32_t floodToldAt_ = 0;
    bool floodTold_ = false;
};

// FNV-1a hash of a string, for comparing network names.
uint32_t hashName(const char* s);

}  // namespace mantis::detect
