// Mantis - tool "eapol": passive WPA handshake and PMKID sniffer.
//
// Listens (receive only) for the EAPOL-Key frames of the WPA 4-way handshake and for PMKIDs, and
// saves them to the SD card in hashcat's 22000 format, to audit the password of a network you own
// offline. It never transmits: to force a device to reconnect so the handshake is sent, use the
// deauth tool on a network you are authorized to test. The parsing and the file format are in
// lib/MantisCore (mantis_eapol), with host tests. Guide: docs/tools/eapol.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "mantis_eapol.h"

namespace mantis::eapol {

void start();                    // take the radio and listen, hopping over the channels
void startOn(uint8_t channel);   // listen on one channel (where a known target lives)
void stop();
bool running();
bool hopping();
uint8_t channel();               // the channel in use now
void poll();                     // called every turn of the main loop

void clearCaptures();
int captureCount();                       // records heard, one per (access point, client)
int crackableCount();                     // records ready to save (PMKID or full handshake, ESSID known)
const Handshakes::Record& capture(int i);
uint32_t eapolFrames();                   // EAPOL frames seen since start

// Save every crackable record to /mantis/handshakes-<time>.hc22000; writes the name into `path`.
bool save(char* path, size_t size);

}  // namespace mantis::eapol
