// Mantis - tool "services": discover the devices on the wired network by the services they announce.
//
// Discovers the devices on the wired network three ways: mDNS (Bonjour/zeroconf - a web UI, a printer,
// a file share, an AirPlay or Chromecast target, a HomeKit accessory), SSDP/UPnP (smart TVs, media
// servers, the router's IGD), and NetBIOS (the computer name of a Windows host). It lists what answers
// - the device name, the kind, its IP and port. A "what is on this network" view, over the wire. For a
// network you own or may test.
//
// mDNS uses the Arduino client (ESPmDNS); SSDP and NetBIOS use UDP sockets and the builders/parsers in
// lib/MantisCore (mantis_netbios). The link is brought up through the ethernet tool (unmount the SD
// card first).
// Guide: docs/tools/services.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::services {

struct Service {
    char name[32];   // the device/instance name it announced
    char kind[16];   // a friendly label for the service (HTTP, Printer, AirPlay, ...)
    uint8_t ip[4];
    uint16_t port;
};

// Query the common mDNS service types and collect what answers. The Ethernet link must be up. Blocks
// about ten seconds. Returns the number of services found, or -1 if the link is not up.
int scan(char* status, size_t statusSize);

int count();
const Service& at(int i);
void clear();

// Async discovery: start it on a background task (so the inter-board link keeps pumping during the
// ~40 s scan on the C5) and poll scanBusy(). Clears the list on start. Used by the link's C5 handler.
void startScan();
bool scanBusy();

// Add a discovered service (dedup by IP+port), for the master to ingest the ones the C5 streams over
// the link when the W5500 is on the C5.
void ingest(const char* name, const char* kind, const uint8_t ip[4], uint16_t port);

}  // namespace mantis::services
