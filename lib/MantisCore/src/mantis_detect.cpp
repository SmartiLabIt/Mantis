// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_detect.h"

#include <string.h>

namespace mantis::detect {

namespace {

bool isHidden(const char* ssid) {
    for (; *ssid; ++ssid) {
        if (*ssid != ' ') return false;
    }
    return true;
}

void copyName(char* to, const char* from) {
    strncpy(to, from, 32);
    to[32] = '\0';
}

}  // namespace

uint32_t hashName(const char* s) {
    uint32_t h = 2166136261u;
    for (; *s; ++s) h = (h ^ static_cast<uint8_t>(*s)) * 16777619u;
    return h;
}

Detector::Detector(Sink sink, void* context, const Limits& limits)
    : sink_(sink), context_(context), limits_(limits) {
    reset(0);
}

void Detector::reset(uint32_t nowMs) {
    memset(channels_, 0, sizeof(channels_));
    memset(aps_, 0, sizeof(aps_));
    memset(twins_, 0, sizeof(twins_));
    apCount_ = 0;
    startedAt_ = nowMs;
    windowStart_ = nowMs;
    newAps_ = 0;
    floodTold_ = false;
    floodToldAt_ = 0;
}

void Detector::emit(const Finding& f) {
    if (sink_) sink_(f, context_);
}

void Detector::deauthFrame(int channelIndex, uint8_t channel, const uint8_t* src, const uint8_t* dst) {
    if (channelIndex < 0 || channelIndex >= kMaxChannels) return;
    Channel& c = channels_[channelIndex];
    c.number = channel;
    ++c.frames;
    memcpy(c.src, src, 6);
    memcpy(c.dst, dst, 6);
}

void Detector::channelWatched(int channelIndex, uint32_t ms, uint32_t nowMs) {
    if (channelIndex < 0 || channelIndex >= kMaxChannels) return;
    Channel& c = channels_[channelIndex];
    const uint32_t n = c.frames;
    c.frames = 0;
    if (ms == 0 || n < limits_.deauthMinFrames) return;
    const uint32_t perSecond = n * 1000 / ms;
    if (perSecond < limits_.deauthMinRate) return;
    if (c.told && nowMs - c.toldAt < limits_.deauthGapMs) return;
    c.told = true;
    c.toldAt = nowMs;
    Finding f {};
    f.kind = Kind::Deauth;
    f.channel = c.number;
    memcpy(f.mac, c.src, 6);
    memcpy(f.mac2, c.dst, 6);
    f.count = perSecond;
    emit(f);
}

Detector::Ap* Detector::find(const uint8_t* bssid) {
    for (int i = 0; i < apCount_; ++i) {
        if (memcmp(aps_[i].bssid, bssid, 6) == 0) return &aps_[i];
    }
    return nullptr;
}

Detector::Ap* Detector::add(const uint8_t* bssid, uint32_t nowMs) {
    Ap* ap;
    if (apCount_ < kMaxAps) {
        ap = &aps_[apCount_++];
    } else {  // full: forget the one not heard for the longest time
        ap = &aps_[0];
        for (int i = 1; i < apCount_; ++i) {
            if (nowMs - aps_[i].lastSeen > nowMs - ap->lastSeen) ap = &aps_[i];
        }
    }
    memset(ap, 0, sizeof(*ap));
    memcpy(ap->bssid, bssid, 6);
    ++newAps_;
    return ap;
}

void Detector::checkTwin(const Ap& ap, uint32_t nowMs) {
    for (int i = 0; i < apCount_; ++i) {
        const Ap& other = aps_[i];
        if (&other == &ap || other.protectedNet == ap.protectedNet) continue;
        if (nowMs - other.lastSeen > limits_.apStaleMs || strcmp(other.ssid, ap.ssid) != 0) continue;
        const uint32_t name = hashName(ap.ssid);
        Twin* slot = &twins_[0];
        for (Twin& t : twins_) {
            if (t.used && t.name == name && nowMs - t.at < limits_.twinGapMs) return;  // already told
            if (!t.used || t.at < slot->at) slot = &t;
        }
        *slot = {name, nowMs, true};
        const Ap& open = ap.protectedNet ? other : ap;
        const Ap& closed = ap.protectedNet ? ap : other;
        Finding f {};
        f.kind = Kind::EvilTwin;
        f.channel = open.channel;
        memcpy(f.mac, open.bssid, 6);
        memcpy(f.mac2, closed.bssid, 6);
        copyName(f.ssid, ap.ssid);
        f.count = 2;
        emit(f);
        return;
    }
}

void Detector::accessPoint(const uint8_t* bssid, const char* ssid, bool protectedNet, uint8_t channel,
                           uint32_t nowMs) {
    Ap* ap = find(bssid);
    if (ap == nullptr) ap = add(bssid, nowMs);
    ap->lastSeen = nowMs;
    ap->channel = channel;
    if (isHidden(ssid)) return;
    const uint32_t name = hashName(ssid);
    bool known = false;
    for (uint8_t i = 0; i < ap->nameCount; ++i) known |= ap->names[i] == name;
    if (!known && ap->nameCount < 4) ap->names[ap->nameCount++] = name;
    const bool changed = strcmp(ap->ssid, ssid) != 0 || ap->protectedNet != protectedNet;
    copyName(ap->ssid, ssid);
    ap->protectedNet = protectedNet;
    if (ap->nameCount >= limits_.karmaNames && !ap->karmaTold) {
        ap->karmaTold = true;
        Finding f {};
        f.kind = Kind::Karma;
        f.channel = channel;
        memcpy(f.mac, bssid, 6);
        copyName(f.ssid, ssid);
        f.count = ap->nameCount;
        emit(f);
    }
    if (changed) checkTwin(*ap, nowMs);
}

void Detector::tick(uint32_t nowMs) {
    if (nowMs - windowStart_ < limits_.floodWindowMs) return;
    const bool learning = nowMs - startedAt_ < limits_.learningMs;
    const bool quiet = floodTold_ && nowMs - floodToldAt_ < 3 * limits_.floodWindowMs;
    if (!learning && !quiet && newAps_ >= limits_.floodNewAps) {
        floodTold_ = true;
        floodToldAt_ = nowMs;
        Finding f {};
        f.kind = Kind::BeaconFlood;
        f.count = newAps_;
        emit(f);
    }
    newAps_ = 0;
    windowStart_ = nowMs;
}

}  // namespace mantis::detect
