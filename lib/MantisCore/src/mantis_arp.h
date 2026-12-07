// Mantis - build and parse ARP-over-Ethernet frames (IPv4).
//
// Pure C++, no hardware: the wired tools use these to read the ARP replies on the local network
// (host discovery) and to craft the requests and replies they send (discovery, and the targeted
// ARP man-in-the-middle). A frame is a full Ethernet II frame: a 14-byte Ethernet header then the
// 28-byte ARP body, 42 bytes in all. Host tests cover it (test/test_arp).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::arp {

constexpr size_t kFrameLen = 42;  // Ethernet header (14) + ARP body (28)

enum Op : uint16_t { Request = 1, Reply = 2 };

// The addresses an ARP frame carries.
struct View {
    uint16_t op = 0;            // Request or Reply
    uint8_t senderMac[6] = {};  // SHA: who sent it
    uint8_t senderIp[4] = {};   // SPA
    uint8_t targetMac[6] = {};  // THA
    uint8_t targetIp[4] = {};   // TPA
};

// Read an Ethernet frame as an IPv4-over-Ethernet ARP frame. Returns false if it is too short or not
// such an ARP frame (wrong EtherType or ARP header fields).
bool parse(const uint8_t* frame, size_t len, View& out);

// Write a full Ethernet + ARP frame into out (needs kFrameLen bytes). Returns the length written, or
// 0 if cap is too small. dstMac/srcMac are the Ethernet header; the four ARP address fields follow.
size_t build(uint8_t* out, size_t cap, uint16_t op, const uint8_t dstMac[6], const uint8_t srcMac[6],
             const uint8_t senderMac[6], const uint8_t senderIp[4], const uint8_t targetMac[6],
             const uint8_t targetIp[4]);

// A broadcast "who has targetIp? tell srcIp" request from (srcMac, srcIp).
size_t buildRequest(uint8_t* out, size_t cap, const uint8_t srcMac[6], const uint8_t srcIp[4],
                    const uint8_t targetIp[4]);

// A reply telling dst that senderIp is at senderMac (used to poison, and to heal, a cache).
size_t buildReply(uint8_t* out, size_t cap, const uint8_t dstMac[6], const uint8_t senderMac[6],
                  const uint8_t senderIp[4], const uint8_t targetMac[6], const uint8_t targetIp[4]);

}  // namespace mantis::arp
