// Mantis - tool "netscan": join one of your networks (station mode) and look at it.
//
// Two things, on a network you own or are authorized to test:
//   - link info: the address Mantis was given, the gateway, the subnet mask and the DNS server;
//   - a port scan of one host (the gateway by default): Mantis opens a TCP connection to each of a
//     short list of common service ports and reports the ones that answer, with the service name.
//
// It does not sweep the whole subnet: that is slow and unreliable on a small device, and finds
// little that the gateway scan and mDNS (the loopmax tool) do not. It scans one host, well.
//
// Joining and scanning block for a few seconds; the screen shows a "working" indicator first.
// The network name and password are saved on the device (Preferences). The port list and the
// service names are in lib/MantisCore (mantis_ports), with host tests.
// Guide: docs/tools/netscan.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::netscan {

// What the network handed us once joined.
struct Link {
    bool joined = false;
    uint8_t ip[4] = {0, 0, 0, 0};
    uint8_t gw[4] = {0, 0, 0, 0};
    uint8_t mask[4] = {0, 0, 0, 0};
    uint8_t dns[4] = {0, 0, 0, 0};
};

// Join a network and read its link info. Blocks until joined or timed out; writes a short result
// into `status`. Returns true if the network was joined.
bool join(const char* ssid, const char* pass, char* status, size_t statusSize);
bool joinSaved(char* status, size_t statusSize);  // same, with the saved network
void leave();                                      // disconnect, give the radio back
bool joined();
const Link& link();

// Port-scan one host for the common services. Blocks a few seconds. Must be joined first. Fills
// the open-ports store (replacing what was there). Returns the number of open ports found, or -1
// if not joined.
int scanHost(const uint8_t ip[4], char* status, size_t statusSize);
int scanGateway(char* status, size_t statusSize);  // scans the gateway from the link info

// Join the saved network if needed, then scan the gateway. One blocking call for the screen.
bool scanSaved(char* status, size_t statusSize);

// Results of the last port scan.
int openCount();
uint16_t openAt(int i);
const uint8_t* lastTarget();  // the host the last scan looked at
void clearPorts();

// Saved Wi-Fi credentials.
bool hasCreds();
void saveCreds(const char* ssid, const char* pass);
void forgetCreds();
const char* savedSsid();
const char* savedPass();  // for the S3 to pass the network on to the C5 (the update over the air)

}  // namespace mantis::netscan
