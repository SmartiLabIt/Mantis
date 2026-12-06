// Mantis - tool "loopmax": find SmartiLab LoopMaxPro devices.
//
// Two ways, both listing only (no attack):
//   - passive: the Wi-Fi scanner sees the devices in access-point mode ("LoopMax-XXXX");
//   - on the network: Mantis joins one of your Wi-Fi networks (station mode) and asks mDNS for the
//     "_loopmaxpro._tcp" service, which every LoopMaxPro device announces with its name, product
//     and version. The network name and password are saved on the device (Preferences).
//
// The recognition and the device store are in lib/MantisCore (mantis_loopmax), with host tests.
// Guide: docs/tools/loopmax.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "mantis_loopmax.h"

namespace mantis::loopmax {

// Passive access-point scan (through the Wi-Fi scanner).
void startAp();
void stopAp();
bool apRunning();
int refreshAp();   // read the scanner, add the "LoopMax-*" access points to the store

// Join a network and ask mDNS for the LoopMaxPro devices. Blocks until done or timed out; writes a
// short result into `status`. Returns true if the network was joined (even if no device answered).
bool browseLan(const char* ssid, const char* pass, char* status, size_t statusSize);
bool browseSaved(char* status, size_t statusSize);  // same, with the saved network

// Saved Wi-Fi credentials for the LAN browse.
bool hasCreds();
void saveCreds(const char* ssid, const char* pass);
void forgetCreds();
const char* savedSsid();

// The device store (access-point finds and mDNS finds, de-duplicated).
int count();
const Device& device(int i);
void clearDevices();

}  // namespace mantis::loopmax
