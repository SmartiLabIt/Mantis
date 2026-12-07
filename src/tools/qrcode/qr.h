// Mantis - tool "qr": show a QR code on the screen (a URL, a Wi-Fi join string, a handoff note).
//
// It holds the text to encode; the QR screen draws it with the display library's built-in QR
// renderer. Set the text from the console (`qr <text>`); the screen shows the current one. For a
// network you own, the Wi-Fi join format is  WIFI:T:WPA;S:<ssid>;P:<pass>;;
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

namespace mantis::qr {

void set(const char* text);  // the text the QR screen encodes
const char* text();          // the current text (empty at start)
bool has();                  // true once a non-empty text is set

}  // namespace mantis::qr
