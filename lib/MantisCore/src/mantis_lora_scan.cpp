// Mantis - the LoRa Scanner's plans and the known networks. See mantis_lora_scan.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_lora_scan.h"

#include <string.h>

#include "mantis_meshcore.h"
#include "mantis_meshtastic.h"

namespace mantis::lorascan {

namespace {

constexpr uint8_t kSyncLoRaWan = 0x34;
constexpr uint8_t kSyncMeshtastic = 0x2B;
constexpr uint8_t kSyncPrivate = 0x12;  // MeshCore, Reticulum (RNode), Mantis Messaging

struct Adder {
    Known* out;
    int cap;
    int n = 0;
    void add(uint8_t net, const char* name, uint32_t freqHz, uint32_t bwHz, uint8_t sf, uint8_t sync, int preset) {
        if (n >= cap || freqHz == 0) return;
        Known& k = out[n++];
        k.net = net;
        k.name = name;
        k.freqHz = freqHz;
        k.bwHz = bwHz;
        k.sf = sf;
        k.sync = sync;
        k.preset = static_cast<int8_t>(preset);
    }
    // The Meshtastic presets in a region band: each where its default channel name puts it.
    void meshtastic(uint32_t startHz, uint32_t endHz) {
        for (int i = 0; i < mesh::presetCount(); ++i) {
            const mesh::Preset& p = mesh::preset(i);
            add(NetMeshtastic, p.name, mesh::frequencyHz(p.name, p.bwHz, startHz, endHz), p.bwHz, p.sf,
                kSyncMeshtastic, i);
        }
    }
};

}  // namespace

const char* planName(uint8_t plan) {
    switch (plan) {
    case PlanUs915: return "US 915";
    case PlanEu433: return "EU 433";
    default: return "EU 868";
    }
}

const char* netName(uint8_t net) {
    switch (net) {
    case NetLoRaWan: return "LoRaWAN";
    case NetMeshtastic: return "Meshtastic";
    case NetMeshCore: return "MeshCore";
    case NetReticulum: return "Reticulum";
    case NetMantis: return "Mantis";
    default: return "LoRa";
    }
}

int knownOf(uint8_t plan, Known* out, int cap) {
    Adder a{out, cap};
    if (plan == PlanUs915) {
        // LoRaWAN US 915, sub-band 2 (the one The Things Network and most gateways use): eight 125 kHz uplink
        // channels from 903.9 MHz, and the 500 kHz one at 904.6 MHz.
        for (uint32_t k = 0; k < 8; ++k) a.add(NetLoRaWan, "", 903900000u + k * 200000u, 125000u, 0, kSyncLoRaWan, -1);
        a.add(NetLoRaWan, "", 904600000u, 500000u, 8, kSyncLoRaWan, -1);
        a.meshtastic(902000000u, 928000000u);
        a.add(NetMeshCore, "USA/Canada", 910525000u, 62500u, 7, kSyncPrivate, -1);
        a.add(NetMantis, "Messaging", 915000000u, 125000u, 9, kSyncPrivate, 4);
    } else if (plan == PlanEu433) {
        a.add(NetLoRaWan, "", 433175000u, 125000u, 0, kSyncLoRaWan, -1);
        a.add(NetLoRaWan, "", 433375000u, 125000u, 0, kSyncLoRaWan, -1);
        a.add(NetLoRaWan, "", 433575000u, 125000u, 0, kSyncLoRaWan, -1);
        a.meshtastic(433000000u, 434000000u);
        a.add(NetMantis, "Messaging", 433000000u, 125000u, 9, kSyncPrivate, 5);
    } else {
        // LoRaWAN EU 868: the three default channels and the five that most networks add, 125 kHz at every
        // SF; and SF7 at 250 kHz on 868.3 MHz.
        static const uint32_t kLw[] = {868100000u, 868300000u, 868500000u, 867100000u,
                                       867300000u, 867500000u, 867700000u, 867900000u};
        for (uint32_t f : kLw) a.add(NetLoRaWan, "", f, 125000u, 0, kSyncLoRaWan, -1);
        a.add(NetLoRaWan, "", 868300000u, 250000u, 7, kSyncLoRaWan, -1);
        a.meshtastic(869400000u, 869650000u);
        for (int i = 0; i < meshcore::presetCount(); ++i) {
            const meshcore::Preset& p = meshcore::preset(i);
            a.add(NetMeshCore, p.name, p.freqHz, p.bwHz, p.sf, kSyncPrivate, i);
        }
        a.add(NetReticulum, "RNS example", 867200000u, 125000u, 8, kSyncPrivate, -1);
        // Mantis Messaging (and the Range test) on its EU frequencies.
        static const uint32_t kMx[] = {868100000u, 868300000u, 868500000u, 869525000u};
        for (int i = 0; i < 4; ++i) a.add(NetMantis, "Messaging", kMx[i], 125000u, 9, kSyncPrivate, i);
    }
    return a.n;
}

int targetsOf(uint8_t plan, Target* out, int cap) {
    Known k[kMaxKnown];
    const int nk = knownOf(plan, k, kMaxKnown);
    int n = 0;
    for (int i = 0; i < nk; ++i) {
        int t = 0;
        while (t < n && !(out[t].freqHz == k[i].freqHz && out[t].bwHz == k[i].bwHz)) ++t;
        if (t == n) {
            if (n >= cap) continue;
            out[n] = Target{};
            out[n].freqHz = k[i].freqHz;
            out[n].bwHz = k[i].bwHz;
            ++n;
        }
        Target& tg = out[t];
        bool have = false;
        for (int s = 0; s < tg.nSync; ++s) have = have || tg.sync[s] == k[i].sync;
        if (!have && tg.nSync < 2) tg.sync[tg.nSync++] = k[i].sync;
        const char* nm = netName(k[i].net);
        if (strstr(tg.label, nm) == nullptr) {
            if (tg.label[0]) strncat(tg.label, " / ", sizeof(tg.label) - strlen(tg.label) - 1);
            strncat(tg.label, nm, sizeof(tg.label) - strlen(tg.label) - 1);
        }
    }
    // Lowest frequency first (then the narrower bandwidth), the way a sweep goes up the band.
    for (int i = 1; i < n; ++i) {
        const Target t = out[i];
        int j = i - 1;
        while (j >= 0 && (out[j].freqHz > t.freqHz || (out[j].freqHz == t.freqHz && out[j].bwHz > t.bwHz))) {
            out[j + 1] = out[j];
            --j;
        }
        out[j + 1] = t;
    }
    return n;
}

int identify(uint8_t plan, uint32_t freqHz, uint32_t bwHz, uint8_t sf, uint8_t sync, Known* out, int cap) {
    Known k[kMaxKnown];
    const int nk = knownOf(plan, k, kMaxKnown);
    int n = 0;
    for (int i = 0; i < nk && n < cap; ++i) {
        const int32_t df = static_cast<int32_t>(k[i].freqHz - freqHz);
        if (df > 2000 || df < -2000 || k[i].bwHz != bwHz) continue;
        if (sf != 0 && k[i].sf != 0 && k[i].sf != sf) continue;
        if (sync != 0 && k[i].sync != sync) continue;
        out[n++] = k[i];
    }
    return n;
}

uint32_t sfListenMs(uint8_t sf, uint32_t bwHz) {
    const uint32_t base = sf <= 9 ? 120u : (sf == 10 ? 220u : (sf == 11 ? 340u : 520u));  // at 125 kHz
    if (bwHz == 0) return base;
    const uint32_t ms = static_cast<uint32_t>(static_cast<uint64_t>(base) * 125000u / bwHz);
    return ms < 40u ? 40u : ms;
}

uint32_t cadMs(uint8_t sf, uint32_t bwHz) {
    if (bwHz == 0) return 0;
    return static_cast<uint32_t>((static_cast<uint64_t>(8u) << sf) * 1000u / bwHz);
}

uint32_t hopCycleMs(uint32_t bwHz) {
    uint32_t ms = 25u;  // the RSSI reading at the end of the pass
    for (uint8_t sf : kHopSf) ms += cadMs(sf, bwHz) + 4u;  // + setting the radio up for each CAD
    return ms;
}

uint8_t bwCode(uint32_t bwHz) {
    if (bwHz <= 7810u) return 0x00;
    if (bwHz <= 10420u) return 0x08;
    if (bwHz <= 15630u) return 0x01;
    if (bwHz <= 20830u) return 0x09;
    if (bwHz <= 31250u) return 0x02;
    if (bwHz <= 41670u) return 0x0A;
    if (bwHz <= 62500u) return 0x03;
    if (bwHz <= 125000u) return 0x04;
    if (bwHz <= 250000u) return 0x05;
    return 0x06;
}

}  // namespace mantis::lorascan
