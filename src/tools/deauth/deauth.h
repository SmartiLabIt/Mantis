// Mantis - deauthentication and WPA-handshake capture, for AUTHORIZED testing of your own network.
//
// The logic the "deauth" / "handshake" console commands and the Deauth screen share. It targets
// one access point, which must be in the Wi-Fi scanner table, so the target is always one you have
// seen. There is no "deauth everything" and no jamming. See docs/tools/deauth.md and
// docs/responsible-use.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::deauth {

enum class State : uint8_t { Idle, Deauth, Kicking, Listening };

// Starts a targeted deauth of `bssid` (looked up in the Wi-Fi scanner for its channel), optionally
// aimed at one client. False if the BSSID has not been scanned. seconds is capped.
bool start(const uint8_t* bssid, const uint8_t* client, uint32_t seconds);

// Starts a handshake capture: kicks the clients of `bssid` for `kickSeconds`, then listens and
// saves the reconnection (the WPA handshake) to the SD card. False without a card or an unscanned
// BSSID.
bool startHandshake(const uint8_t* bssid, uint32_t kickSeconds);

void stop();

// Remote mode: the C5 holds the radio and runs the deauth/handshake, streaming the capture to this
// board's SD (see link.cpp). remoteKick()/remoteHandshake() are what the C5 runs locally when the
// master asks; ingestStatus() feeds the C5's progress back so state()/framesSent()/etc. mirror it.
bool remoteKick(const uint8_t* bssid, uint8_t channel, const uint8_t* client, uint32_t seconds);
bool remoteHandshake(const uint8_t* bssid, uint8_t channel, uint32_t kickSeconds);
void ingestStatus(State st, uint32_t framesOrEapol, uint32_t secondsLeft);
void setRemotePath(const char* path);

State state();
bool busy();                 // deauthing, kicking or listening
const char* targetSsid();
const uint8_t* targetBssid();
uint8_t targetChannel();
uint32_t framesSent();
uint32_t secondsLeft();

// Handshake: EAPOL frames seen so far (a full four-way handshake is 4), and the saved file.
uint32_t handshakeEapol();
const char* handshakePath();
// Set once a handshake finishes: true if at least four EAPOL frames were captured.
bool handshakeDone();
bool handshakeCaptured();

}  // namespace mantis::deauth
