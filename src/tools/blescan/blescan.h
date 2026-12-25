// Mantis - Bluetooth LE scanner: the devices around, from their advertisements, and the trackers
// among them (Apple Find My and AirTag, Samsung SmartTag, Tile, Chipolo, Google Find My Device).
//
// The scan is passive: the radio only listens to the advertisements that devices broadcast and
// never sends a scan request. Names appear only for devices that put them in their advertisement.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::blescan {

struct Device {
    uint8_t addr[6];          // most significant byte first, as printed
    uint8_t addrType;         // 0 public, 1 random
    char name[24];            // empty when not advertised
    int8_t rssi;              // last heard, dBm
    int8_t bestRssi;
    int8_t txPower;           // advertised, dBm; -128 when not advertised
    uint16_t company;         // Bluetooth company identifier of the manufacturer data; 0xFFFF none
    const char* vendor;       // from the company or the services; "" when unknown
    const char* kind;         // what it looks like: "AirPods", "iBeacon"...; "" when unknown
    const char* tracker;      // tracker family, nullptr when not a tracker
    bool separated;           // a tracker that says it is away from its owner
    uint16_t services[4];     // 16-bit service UUIDs advertised (list or service data)
    uint8_t serviceCount;
    uint32_t firstSeen;       // millis()
    uint32_t lastSeen;
    uint32_t heard;           // advertisements received
};

constexpr int kMaxDevices = 128;
constexpr uint32_t kFreshMs = 30000;

void start();
void stop();
bool running();
// Whether the Bluetooth controller (the radio part) starts, for the Diagnostics screen: true at once
// while a Bluetooth tool has the stack up; otherwise the controller is started and stopped again, which
// gives its memory back (the whole stack would keep about 110 KB of internal RAM until a restart).
bool controllerStarts();
// Called by the tool at every turn of the main loop.
void poll();

void clear();
int count();
int trackers();          // among the fresh devices
// Sorted: trackers first, then by signal; devices not heard lately last.
const Device& at(int index);
bool fresh(const Device& d);
uint32_t dropped();      // advertisements lost because the main loop was busy

// Observe every advertisement as it is handled (in the main loop, not the radio task), raw. One
// observer; pass nullptr to clear. Used by the beacon decoder so the scanner need not keep the raw
// bytes of every device.
using RawObserver = void (*)(const uint8_t* addr, uint8_t addrType, int8_t rssi, const uint8_t* data, uint8_t len);
void setRawObserver(RawObserver cb);

struct Stats {
    uint32_t received;       // advertisements handed over by the Bluetooth stack
    uint32_t dropped;
    uint32_t windows;        // scan windows started (one every 10 s)
    uint32_t startFailures;  // scan windows the stack refused to start
};
Stats stats();

// "public", "random static", "random private".
const char* addressKind(const Device& d);
// The service UUIDs as "FEF3 FE2C", or "" when none.
void servicesText(const Device& d, char* buf, size_t size);

// Saves the table as CSV on the SD card; writes the file name into `path`.
bool save(char* path, size_t size);

}  // namespace mantis::blescan
