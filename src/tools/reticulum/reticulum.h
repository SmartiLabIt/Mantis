// Mantis - tool "reticulum": Reticulum on LoRa. A passive reader of the network, and an RNode for a host.
//
// It runs on the board with the display (the S3) and drives the SX1262 on the C5 over the link, with the
// LoRa settings of the Reticulum network to listen to (frequency, bandwidth, spreading factor, coding rate;
// sync word 0x12, the preamble and the low data rate optimisation worked out the way an RNode does, so
// both ends agree). Each LoRa frame carries the RNode framing - one header byte, and packets longer than
// 254 bytes split in two frames - and is put back together into a Reticulum packet.
//
// Reading: announces are in clear. Each one gives a destination - its hash, the application (LXMF, a
// NomadNet node...), the display name in its app data, the hops it came over - and is checked: the
// destination hash against the public key and the application, the Ed25519 signature against the key. The
// other packets (data, link requests, proofs) are encrypted end to end; the traffic log shows their type,
// destination and size. Packets masked with an interface access code show only that.
//
// RNode: the Mantis becomes the radio of a computer running Reticulum (RNS), over the USB cable. The
// console port then speaks the RNode protocol (KISS frames): the host finds it, sets the frequency,
// bandwidth, power, spreading factor and coding rate, turns the radio on, and exchanges packets - the
// ones it hands over go on the air (through the C5: listen before talk, the band's duty cycle and power
// limit), the ones heard come back with their RSSI and SNR. The packets are also read, as above. The
// console is silent meanwhile; typing "mantis" and Enter on it, or Stop on the screen, ends the mode. The
// host closing the port resets the S3 (its native USB): the mode then comes back by itself.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::reticulumtool {

constexpr int kMaxDests = 40;
constexpr int kMaxLog = 16;

struct Params {
    uint32_t freqHz = 867200000u;
    uint32_t bwHz = 125000u;
    uint8_t sf = 8;
    uint8_t cr = 5;  // 5-8 = 4/5..4/8
};

struct Dest {
    uint8_t hash[16] = {};
    uint8_t identity[16] = {};
    uint8_t nameHash[10] = {};
    char name[33] = "";
    uint32_t lastMs = 0;
    int8_t rssi = 0, snr = 0;  // of its last announce heard on the air
    uint8_t hops = 0;
    bool verified = false;     // destination hash and signature checked
    bool viaTransport = false; // its last announce came through a transport node
    bool ratchet = false;
    bool stamped = false;
    bool local = false;        // announced by our RNode's host (not heard on the air)
    uint32_t announces = 0;
};

struct LogLine {
    uint32_t ms = 0;
    uint8_t flags = 0;  // the packet's flags byte
    uint8_t hops = 0;
    int8_t rssi = 0;
    bool sent = false;  // handed over by the RNode's host and sent
    uint16_t len = 0;
    char text[60] = "";
};

void start();  // listen with the stored settings (the screen opens)
void stop();
void poll();
bool running();
bool radioUp();

const Params& params();
void setParams(const Params& p);  // kept on the device; restarts the receive
int presetCount();
const char* presetName(int i);
const Params& preset(int i);
int presetIdx();  // the preset the settings match, -1 = custom

uint32_t frames();     // LoRa frames received
uint32_t packets();    // Reticulum packets put together (on the air and, in RNode mode, sent)
uint32_t typeCount(uint8_t packetType);
uint32_t masked();     // with an interface access code
uint32_t unreadable(); // too short to be a Reticulum packet

int destCount();
const Dest& dest(int i);  // most recently heard first
const Dest* findDest(const uint8_t hash[16]);
void destLabel(const Dest& d, char* out, unsigned size);  // the name, else the application and the hash

int logCount();
const LogLine& logLine(int i);  // 0 = the oldest

uint32_t changes();

// ---- RNode mode ----
struct RNode {
    bool active = false;
    bool detected = false;   // the host found us (detect command)
    uint32_t hostMs = 0;     // the last command from the host
    bool left = false;       // the host said it left
    bool radioOn = false;
    Params p;                // what the host set
    uint8_t txDbm = 0;
    uint32_t toAir = 0;      // packets the host handed over that went on the air
    uint32_t fromAir = 0;    // packets heard, passed to the host
    uint32_t refused = 0;    // not sent: the duty cycle, the radio
    uint32_t queueFull = 0;  // not sent: the queue was full
    int8_t lastRssi = 0, lastSnr = 0;
};
bool rnodeStart();  // false without the C5
void rnodeStop();
// At startup: after a reset from the USB port while the RNode mode was on (the host closing the port resets
// the S3), the mode comes back by itself, so Reticulum finds it again when it reconnects.
void boot();
const RNode& rnode();

// Self-test (console `reticulum selftest`): an announce made by Reticulum 1.6.2 - parse, destination hash,
// Ed25519 signature. True when all pass; `detail` says which part failed.
bool selfTest(const char** detail);

}  // namespace mantis::reticulumtool
