// Mantis - Wi-Fi packet monitor, attack detection and packet capture.
//
// The radio is put in promiscuous mode: it receives every frame on its channel, without sending
// anything. The monitor either hops over all the channels (250 ms each) or stays on one, counts
// the frames by kind, and watches the management frames for signs of an attack. The capture
// writes the frames to the SD card in PCAP format, for Wireshark.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

namespace mantis::monitor {

constexpr uint32_t kDwellMs = 250;          // time on each channel while hopping
constexpr int kHistory = 60;                // seconds of history on a locked channel
constexpr int kMaxAlerts = 20;

void start();   // hopping
void stop();    // also stops a capture
bool running();
// Called by the tool at every turn of the main loop.
void poll();

void hop();                    // visit every channel in turn
void lock(uint8_t channel);    // stay on one channel
void band(int b);              // 1 = 2.4 GHz, 2 = 5 GHz: hop only within that band (the two-board Monitor)
int currentBand();             // 1 or 2
bool hopping();
uint8_t channel();             // the channel the radio is on now

// The channels of this chip: 1-13, and the 5 GHz ones on the ESP32-C5.
int channelCount();
uint8_t channelAt(int index);
int channelIndex(uint8_t channel);   // -1 if not one of them
// Frames per second heard on a channel the last time it was measured.
uint32_t channelRate(int index);

// Frames per second during the last second, on the channel(s) visited.
struct Rates {
    uint32_t total, mgmt, ctrl, data;
    uint32_t beacons, probes, deauths;   // deauths: deauthentication and disassociation frames
};
Rates rates();

// WPA handshake frames (EAPOL) seen since the monitor started. A full four-way handshake is 4.
uint32_t eapolCount();

// Frames per second on the locked channel, one value a second, oldest first.
int history(uint16_t* out, int max);

enum class AlertKind : uint8_t { Deauth, EvilTwin, Karma, BeaconFlood };

struct Alert {
    AlertKind kind;
    uint32_t at;          // millis()
    time_t when;          // local time, 0 if the clock is not set
    uint8_t channel;
    uint8_t mac[6];       // the access point, or the sender of the deauthentication frames
    uint8_t mac2[6];      // the target of the deauthentication frames (FF:FF:... = everyone)
    char ssid[33];
    uint32_t count;       // frames, names or networks, depending on the kind
};

int alertCount();
const Alert& alert(int index);   // newest first
const char* alertName(AlertKind kind);

// Remote mode: the master mirrors the figures the C5 streams (see link.cpp).
void ingestStats(const Rates& r, uint8_t channel, uint32_t eapol, uint8_t band);
void ingestChannels(const uint8_t* channels, const uint16_t* rates, int count);
void ingestAlertsBegin();
void ingestAlert(const Alert& a);
// One line: "Deauth flood on channel 6: 42 frames/s from AA:BB:..., to everyone".
void describe(const Alert& a, char* buf, size_t size);
void clearAlerts();

}  // namespace mantis::monitor

namespace mantis::capture {

// Starts writing every frame the monitor receives to /mantis/cap-<time>.pcap; starts the monitor
// if needed. False without an SD card or memory.
bool start(char* path, size_t size);
void stop();
bool running();
const char* path();
uint32_t packets();
uint32_t bytes();
uint32_t dropped();   // frames lost because the card could not keep up
// Bytes kept of each frame (64 to 2346, default 512): enough for every header.
void setSnap(uint16_t bytes);
uint16_t snap();

// Sink mode: when a sink is set, the capture streams the PCAP bytes to it instead of writing an SD
// card (used on the C5, which has no card: the S3 receives the bytes over the link and writes them).
// nullptr (the default) restores SD-card mode.
using Sink = void (*)(const uint8_t* data, size_t len);
void setSink(Sink s);

// Keep only EAPOL frames (the WPA handshake), dropping all other traffic. A handshake is then a few
// hundred bytes - small enough for the inter-board link and a RAM-tight board. Off by default.
void setEapolOnly(bool on);

}  // namespace mantis::capture
