// Mantis - tool "eviltwin": finds access points that impersonate a network by its name.
//
// It reads the access points the Wi-Fi scanner has seen and groups them by name, flagging the
// suspicious ones (an open copy of a protected network, a weaker-security twin, or several access
// points sharing a name). Passive - it uses the scanner, and never transmits. The detection is in
// lib/MantisCore (mantis_eviltwin), with host tests. Guide: docs/tools/eviltwin.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include "mantis_eviltwin.h"

namespace mantis::eviltwin {

void start();           // start the Wi-Fi scanner (the source of the access points)
void stop();            // stop it
bool running();

int refresh();          // re-analyse the scanner table; returns the number of findings
int findingCount();
const Finding& finding(int i);

}  // namespace mantis::eviltwin
