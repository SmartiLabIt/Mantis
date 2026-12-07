// Mantis - tool "services": discover the devices on the wired network by the services they announce.
//
// Many devices announce their services over mDNS (Bonjour / zeroconf): a web UI, a printer, a file
// share, an AirPlay or Chromecast target, a HomeKit accessory. This asks for a set of the common
// service types and lists what answers - the device name, the kind of service, its IP and port. A
// friendly "what is on this network" view, over the wire. For a network you own or may test.
//
// It uses the Arduino mDNS client (ESPmDNS) over the wired interface. The link is brought up through
// the ethernet tool (unmount the SD card first).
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

}  // namespace mantis::services
