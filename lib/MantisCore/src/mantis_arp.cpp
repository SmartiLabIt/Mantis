// Mantis - ARP-over-Ethernet frames. See mantis_arp.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_arp.h"

#include <cstring>

namespace mantis::arp {

namespace {

constexpr uint8_t kEtherTypeArp[2] = {0x08, 0x06};
constexpr uint8_t kHtypeEthernet[2] = {0x00, 0x01};
constexpr uint8_t kPtypeIpv4[2] = {0x08, 0x00};

void put6(uint8_t* p, const uint8_t v[6]) { memcpy(p, v, 6); }
void put4(uint8_t* p, const uint8_t v[4]) { memcpy(p, v, 4); }

}  // namespace

bool parse(const uint8_t* frame, size_t len, View& out) {
    if (frame == nullptr || len < kFrameLen) return false;
    if (frame[12] != kEtherTypeArp[0] || frame[13] != kEtherTypeArp[1]) return false;  // EtherType
    if (frame[14] != kHtypeEthernet[0] || frame[15] != kHtypeEthernet[1]) return false;  // HTYPE
    if (frame[16] != kPtypeIpv4[0] || frame[17] != kPtypeIpv4[1]) return false;  // PTYPE
    if (frame[18] != 6 || frame[19] != 4) return false;  // HLEN / PLEN

    out.op = static_cast<uint16_t>((frame[20] << 8) | frame[21]);
    memcpy(out.senderMac, frame + 22, 6);
    memcpy(out.senderIp, frame + 28, 4);
    memcpy(out.targetMac, frame + 32, 6);
    memcpy(out.targetIp, frame + 38, 4);
    return true;
}

size_t build(uint8_t* out, size_t cap, uint16_t op, const uint8_t dstMac[6], const uint8_t srcMac[6],
             const uint8_t senderMac[6], const uint8_t senderIp[4], const uint8_t targetMac[6],
             const uint8_t targetIp[4]) {
    if (out == nullptr || cap < kFrameLen) return 0;
    // Ethernet header
    put6(out + 0, dstMac);
    put6(out + 6, srcMac);
    out[12] = kEtherTypeArp[0];
    out[13] = kEtherTypeArp[1];
    // ARP body
    out[14] = kHtypeEthernet[0];
    out[15] = kHtypeEthernet[1];
    out[16] = kPtypeIpv4[0];
    out[17] = kPtypeIpv4[1];
    out[18] = 6;  // HLEN
    out[19] = 4;  // PLEN
    out[20] = static_cast<uint8_t>(op >> 8);
    out[21] = static_cast<uint8_t>(op & 0xFF);
    put6(out + 22, senderMac);
    put4(out + 28, senderIp);
    put6(out + 32, targetMac);
    put4(out + 38, targetIp);
    return kFrameLen;
}

size_t buildRequest(uint8_t* out, size_t cap, const uint8_t srcMac[6], const uint8_t srcIp[4],
                    const uint8_t targetIp[4]) {
    const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const uint8_t zero[6] = {0, 0, 0, 0, 0, 0};
    return build(out, cap, Request, bcast, srcMac, srcMac, srcIp, zero, targetIp);
}

size_t buildReply(uint8_t* out, size_t cap, const uint8_t dstMac[6], const uint8_t senderMac[6],
                  const uint8_t senderIp[4], const uint8_t targetMac[6], const uint8_t targetIp[4]) {
    return build(out, cap, Reply, dstMac, senderMac, senderMac, senderIp, targetMac, targetIp);
}

}  // namespace mantis::arp
