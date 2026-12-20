// Mantis - tool "webshare": share the SD card over Wi-Fi.
//
// The S3's own Wi-Fi is otherwise unused (the C5 is the recon/attack radio), so it hosts a local
// access point and a small web server that serves a responsive file browser for the SD card: list,
// download, delete and format, all from a phone or PC a metre away, without pulling the card. The
// server runs on its own task so a download never blocks the UI; while it is active it owns the SD
// (the SD card screen steps aside). Access is gated by the AP password, shown on the device screen.
//
// The SD is on the S3 and Wi-Fi is the internal radio (no SPI-bus conflict with the card), so this
// works with the C5 unplugged. See docs/tools/webshare.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

namespace mantis::webshare {

bool start();            // bring up the AP + web server; false if no SD card or the AP fails
void stop();             // tear it down and hand the radio back
bool active();           // the AP + server are up

const char* ssid();      // the AP SSID (the name it uses, valid before start too)
const char* password();  // the AP password (generated once, kept in NVS)
const char* url();        // the address to open in a browser once connected
int clients();           // stations currently joined to the AP

}  // namespace mantis::webshare
