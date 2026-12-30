// Mantis - tool "update": the update over the air from smartilab.it, for both boards.
//
// The S3 runs it, with its screen and buttons; the C5 is the device's way to the internet for it, over its
// Wi-Fi (the saved network, 2.4 or 5 GHz) or the cable on its W5500, as the user chooses. The S3 has the
// console's ticket of each board's released version (fetched by the C5), checks the signature, the
// product, the board, the chip, that the version is newer and that the partition table is the same. Then
// both new apps are written into the free slots and checked - the C5 downloads its own, and the S3's,
// which the S3 takes over the link - before either is set to start: the C5's first, then the S3's. The two
// boards run one version, so they update together: without an answer from the C5 the console is not even
// asked, and nothing is installed unless the check went through for both. A new app proves itself before
// it is kept, and the two boards keep theirs together: one that does not goes back, and takes the other
// board's back too (see fwupdate.cpp).
//
// The rules come from the SmartiLab console (docs/tools/update.md has them for this firmware).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::fwupdate {

enum class Net : uint8_t { Wifi, Lan };

enum class Phase : uint8_t {
    Idle,
    Connecting,   // joining the Wi-Fi network / bringing the cable up
    Checking,     // asking for the tickets
    Checked,      // results in boards
    Installing,   // see `step`
    Restarting,   // done: the S3 restarts
    Failed,       // see `message`
};

enum class Board : uint8_t {
    Unknown,      // not checked yet
    UpToDate,     // the released version is not newer
    Available,    // a newer version: `latest`, `notes`
    NeedsPc,      // a newer version, but it changes the partition table: install it from the PC
    NotReleased,  // the console has no released version for this board
    Missing,      // the board is not there (the C5 does not answer)
    Error,        // the ticket could not be had or did not check out: `reason`
};

struct BoardStatus {
    Board state;
    char current[28];   // the version it runs
    char latest[24];    // the released one
    char notes[480];    // the news of the released version, one per line
    char reason[64];    // why Error / NeedsPc
    uint32_t size;      // bytes of the new app
};

// The Wi-Fi network for the update: what the last scan, test or check found.
enum class WifiState : uint8_t {
    Unknown,   // not tried since the start
    Scanning,  // looking for networks
    Scanned,   // the list is ready (scanCount / scanAt)
    Joining,     // connecting to it, or checking the internet through it
    Joined,      // the Wi-Fi connected (the internet not tried yet)
    Online,      // the Wi-Fi connected and smartilab.it answered
    NoInternet,  // the Wi-Fi connected, smartilab.it did not answer: wifiMsg says why
    Failed,      // the Wi-Fi did not connect: wifiMsg says why (wrong password, not found...)
};

// The cable on the C5's Ethernet, as the last check found it.
enum class Cable : uint8_t { Unknown, Up, NoCable, NoAddress, NoC5 };

struct WifiNet {
    char ssid[33];
    int8_t rssi;
    bool open;   // no password
    bool band5;  // heard on 5 GHz only
};

struct Status {
    Phase phase;
    WifiState wifi;
    char wifiMsg[64];
    Cable cable;
    Net net;
    BoardStatus s3;
    BoardStatus c5;
    char step[48];      // what the install is doing ("C5: sending the program")
    char message[96];   // the outcome, or what went wrong
    uint32_t done;      // progress of the current step
    uint32_t total;
    bool installable;       // the last check found a newer version and went through for both boards
    bool availableAtStart;  // the check at start found a newer version (for the menu)
};

// A copy of the current status (the job runs on its own task).
Status status();
bool busy();

// Start a check / an install on the job's task. False if one is running, or (install) if nothing can be
// installed: see Status::installable.
bool startCheck(Net net);
bool startInstall();

// The Wi-Fi network: a scan of the networks the C5 can join (2.4 and 5 GHz), and a test in which the C5
// connects to one and asks smartilab.it; the network is saved only if the C5 joined it. False if a job is
// running.
bool startScan();
int scanCount();
bool scanAt(int i, WifiNet& out);
bool startJoin(const char* ssid, const char* pass);
// After a failed try: the saved network is still the one it was, so its state goes back to not tried.
void forgetWifiTry();

// The network for the update, and the check at start: saved settings.
Net net();
void setNet(Net net);
bool checkAtStart();
void setCheckAtStart(bool on);

// The address of the product's page, for "install it from the PC".
const char* pcInstallUrl();

}  // namespace mantis::fwupdate
