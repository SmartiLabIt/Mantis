// Mantis - who uses the Wi-Fi radio.
//
// The radio does one job at a time: the scanner asks the driver to scan, the monitor puts it in
// promiscuous mode on one channel. A tool that takes the radio stops the one that had it, so
// opening the Monitor while the Wi-Fi scanner runs simply switches from one to the other.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

namespace mantis::wifiradio {

using StopFn = void (*)();

// Takes the radio for the tool whose stop function is `stop`: stops the previous owner first,
// then turns the radio on (station mode, not connected; 2.4 and 5 GHz where the chip has both).
void claim(StopFn stop);
// Gives the radio back and turns it off, if `stop` still owns it.
void release(StopFn stop);
// Whether the Wi-Fi driver starts, for the Diagnostics screen: true at once while a tool has the radio
// on; otherwise the driver is started in station mode and stopped again (about a tenth of a second).
bool selfTest();

}  // namespace mantis::wifiradio
