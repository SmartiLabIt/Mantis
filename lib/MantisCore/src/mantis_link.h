// Mantis - framing for the S3<->C5 inter-board link.
//
// Pure logic, no hardware: encodes and decodes the small frames the two boards exchange over the
// UART control channel. Framing is flag-delimited with byte stuffing (SLIP/HDLC style): a frame is
// 0x7E | stuffed(type, len, payload, crc8) | 0x7E. crc8 covers type, len and the payload. Inside the
// body a 0x7E or 0x7D byte is escaped as 0x7D followed by (byte XOR 0x20), so 0x7E only ever marks a
// frame boundary - any 0x7E resynchronises the decoder cleanly. The UART wiring lives on each board;
// this is shared and host-tested (test/test_link).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::link {

constexpr uint8_t kSof = 0x7E;  // frame flag
constexpr uint8_t kEsc = 0x7D;  // escape byte for a 0x7E or 0x7D inside the body
constexpr uint8_t kMaxPayload = 255;

// Message types. PING/PONG validate the link; the rest are the control channel, added as built.
enum Type : uint8_t {
    Ping = 0x01,  // master -> slave, keep-alive
    Pong = 0x02,  // slave -> master, reply to a ping
    Cmd = 0x10,   // master -> slave, payload[0] is a command id, the rest its arguments
    Resp = 0x11,  // slave -> master, the reply to a command (payload is the result)
    RemoteCmd = 0x20,  // master -> slave, payload is a console command line to run on the slave
    RemoteOut = 0x21,  // slave -> master, a chunk of the command's console output
    RemoteEnd = 0x22,  // slave -> master, the command has finished
    WifiNet = 0x30,    // slave -> master, one scanned network: bssid[6] ch rssi auth phy ssid...
    WifiEnd = 0x31,    // slave -> master, the Wi-Fi list is complete
    StaInfo = 0x32,    // slave -> master, one station: mac[6] rssi ch hasAp bssid[6] probe...
    StaEnd = 0x33,     // slave -> master, the station list is complete
    ProbeInfo = 0x34,  // slave -> master, one probed name: reqs(2) devices rssi ch ssid...
    ProbeEnd = 0x35,   // slave -> master, the probe list is complete
    HiddenInfo = 0x36, // slave -> master, one hidden AP: bssid[6] ch revealed ssid...
    HiddenEnd = 0x37,  // slave -> master, the hidden list is complete
    RssiSample = 0x40, // slave -> master, one RSSI sample of the tracked AP: rssi(int8) heard(1/0)
    HoneypotInfo = 0x41, // slave -> master, one decoy client: mac[6] connects(1) online(1)
    HoneypotEnd = 0x42,  // slave -> master, the decoy client list is complete
    CapturePcap = 0x43,  // slave -> master, a chunk of raw PCAP bytes to append to the capture file
    CaptureEnd = 0x44,   // slave -> master, the capture is flushed: the master may close the file
    AttackStat = 0x45,   // slave -> master, deauth/handshake progress: state(1) framesOrEapol(2) secsLeft(1)
    PwnPeer = 0x46,      // slave -> master, one Pwnagotchi unit: mac[6] ch rssi pwndTot(4) pwndRun(4) name\0 ver\0
    PwnEnd = 0x47,       // slave -> master, the Pwnagotchi unit list is complete
    EapolRec = 0x48,     // slave -> master, one handshake record summary: ap[6] sta[6] ch keyVer flags essid...
    EapolEnd = 0x49,     // slave -> master, the handshake record list is complete
    MonStats = 0x4A,     // slave -> master, Monitor figures: 7 rates(2 each) channel(1) band(1) eapol(2)
    MonChan = 0x4B,      // slave -> master, the band's channels: count(1) then [channel(1) rate(2)]*count
    MonAlertBegin = 0x4C, // slave -> master, start of the alert list (clears it on the master)
    MonAlert = 0x4D,     // slave -> master, one alert: kind(1) channel(1) mac[6] mac2[6] count(2) ssid...
    EthInfo = 0x4E,      // slave -> master, the wired-Ethernet status (EthStatus), reply to an eth command
    EthHost = 0x4F,      // slave -> master, one host from the ARP sweep: ip[4] mac[6]
    EthHostEnd = 0x50,   // slave -> master, the ARP sweep is complete
    EthPort = 0x51,      // slave -> master, one open TCP port from a wired port scan: port(2)
    EthScanEnd = 0x52,   // slave -> master, the wired port scan is complete
    EthSvc = 0x53,       // slave -> master, one discovered service: ip[4] port(2) kind\0 name\0
    EthSvcEnd = 0x54,    // slave -> master, the service discovery is complete
    ArpSnap = 0x55,      // slave -> master, arpwatch snapshot: bindings(2) alertTotal(2) n(1) [ip[4] mac[6] kind]*n
    NbrSnap = 0x56,      // slave -> master, lldp snapshot: framesSeen(4) has(1) Neighbour(blob)
    MitmSnap = 0x57,     // slave -> master, mitm snapshot: running(1) victimIp[4] victimMac[6] gwIp[4] gwMac[6] toGw(4) toHost(4)
    Nrf24Snap = 0x58,    // slave -> master, 2.4 GHz scanner snapshot: present(1) sweeps(4) level[126]
    MouseSnap = 0x59,    // slave -> master, Mousejack snapshot: present(1) channel(1) n(1) [addr[5] ch packets(2) maxLen]*n
    MouseCapture = 0x5A, // slave -> master, one captured nRF24 packet: channel(1) payloadLen(1) raw[32]
    DiagInfo = 0x5B,     // slave -> master, the module self-check (DiagReport), reply to a "get diag" command
    SubghzInfo = 0x5C,   // slave -> master, the Sub-GHz (CC1101) status (SubghzStatus), reply to a subghz command
    SubghzScan = 0x5D,   // slave -> master, a Sub-GHz frequency sweep: count(1) then [freqHz(4) rssi(int8)]*count
    SubghzCapData = 0x5E,  // slave -> master, a chunk of the last capture's edges: offset(2) then edges(uint16)*
    SubghzCapEnd = 0x5F,   // slave -> master, the capture transfer is complete: total edge count(2)
    LoraSnap = 0x60,       // slave -> master, the LoRa (SX1262) receive snapshot (LoraStatus): energy + SF scan
    LoraPkt = 0x61,        // slave -> master, one captured LoRa packet: rssi(int8) snr(int8) crcOk(1) len(1) payload[len]
    LoraTx = 0x62,         // slave -> master, the end of a LoRa send: result(1) airMs(2) waitMs(4), all LE
    LoraPktHead = 0x63,    // slave -> master, the first bytes of a packet longer than one LoraPkt holds (251):
                           // the LoraPkt that follows carries the full len and the rest of the payload
    LoraBand = 0x64,       // slave -> master, one row of the Waterfall's band sweep: n(1) sweeps(1) then n bins,
                           // each the strongest reading as -dBm (0 = no reading)
    EthJob = 0x65,         // slave -> master, a wired job ended: kind(1) result(1) (EthJobKind, EthJobResult)
    Ota = 0x70,            // both ways, the update over the air: payload[0] is the operation. FROZEN, see
                           // mantis_otalink.h - every version keeps it, so any S3 can update any C5
};

// A wired job the master asks the slave for. The slave brings its Ethernet up and waits for an address
// first, so a job can end without having run; the EthJob frame says how it ended.
enum EthJobKind : uint8_t {
    EthJobUp = 1,
    EthJobHosts = 2,
    EthJobScan = 3,
    EthJobServices = 4,
    EthJobLldp = 5,
    EthJobArpWatch = 6,
};
enum EthJobResult : uint8_t {
    EthJobOk = 0,
    EthJobNoChip = 1,   // the W5500 does not answer
    EthJobNoLink = 2,   // no cable, or no link on it
    EthJobNoIp = 3,     // a link, but no DHCP address
    EthJobBusy = 4,     // another wired job is running
    EthJobStopped = 5,  // the link was taken down, or the job stopped, before it ended
    EthJobRadio = 6,    // a radio tool took the shared SPI bus back while the job ran
};

// The slave's hardware summary, sent as the Resp to the "get info" command, for the System screen.
// Both boards build it with the same toolchain, so the layout matches on the wire.
struct PeerInfo {
    char model[16];       // "ESP32-C5"
    char firmware[28];    // version string, e.g. "0.1.0+<hash>"
    uint32_t heapFreeKB;
    uint32_t heapMinKB;
    uint32_t uptimeS;
    uint16_t revision;    // major * 100 + minor
    uint16_t cpuMhz;
    uint16_t flashMB;
    uint16_t psramMB;     // 0 = none
    uint8_t mac[6];
    uint8_t cores;
    uint8_t caps;         // bit0 = Wi-Fi 2.4, bit1 = Wi-Fi 5, bit2 = BLE
};

// The slave's wired-Ethernet (W5500) status, sent as an EthInfo frame when the master drives the
// Ethernet over the link (the Ethernet screen on the S3 brings the C5's link up/down or refreshes
// it). Mirrors the fields the screen shows; same layout on both boards (same toolchain).
struct EthStatus {
    uint8_t started;      // the driver is up
    uint8_t linkUp;       // a cable is in and the link is up
    uint8_t hasIp;        // DHCP (or a static address) gave an address
    uint8_t fullDuplex;
    uint16_t speedMbps;   // 10 or 100
    uint8_t ip[4];
    uint8_t gw[4];
    uint8_t mask[4];
    uint8_t dns[4];
    char mac[18];         // "AA:BB:CC:DD:EE:FF"
};

// One module's health in a DiagReport: a short name and whether it is up (present/responding).
struct DiagModule {
    char name[14];   // "Wi-Fi", "nRF24", "Sub-GHz", "Ethernet"
    uint8_t up;      // 1 = present/responding, 0 = down or absent
};

// The slave's module self-check, sent as a DiagInfo frame (reply to the "get diag" command), for the
// Diagnostics screen's C5 tab. Same layout on both boards (same toolchain); fits in one frame payload.
struct DiagReport {
    uint8_t count;        // modules filled in items[] (<= 12)
    DiagModule items[12];
};

// The slave's Sub-GHz (CC1101) status, sent as a SubghzInfo frame when the master drives the Sub-GHz
// radio over the link (the Sub-GHz screens on the S3 set the frequency, read RSSI, capture and replay).
// Fields are ordered uint32 -> uint16 -> uint8 so the layout has no padding and matches on both boards.
struct SubghzStatus {
    uint32_t freqHz;    // the current carrier frequency
    uint32_t code;      // the last capture decoded as an EV1527 / PT2262 fixed code (0 = none / raw)
    uint16_t capEdges;  // edges in the last capture (0 = nothing captured)
    uint8_t present;    // 1 = the CC1101 answered on SPI
    uint8_t version;    // the CC1101 VERSION byte
    int8_t rssi;        // dBm at the current frequency
    uint8_t bits;       // decoded bit count (0 = raw / not a recognised fixed code)
    uint8_t ok;         // the last freq/learn/replay command succeeded
    uint8_t pad;        // reserved; keeps the size the same on both boards
};

// The slave's LoRa (SX1262) receive snapshot, pushed as a LoraSnap frame ~4x a second while the receive
// mode runs on the C5. The master caches it for the Monitor and Sniffer screens on the S3. RSSI figures
// are the current level and the rolling floor/peak of the receive band (energy, independent of the modem
// config). When sf == 0 the C5 is sweeping the SFs on this frequency (Auto discovery): seenMask/decodedMask
// have bit i set for SF (7 + i) where a preamble was detected / a packet decoded, sfRssi[i] its RSSI, and
// curSf is the SF being listened on right now. Actual packets stream separately as LoraPkt. Fields are
// ordered uint32 -> int8 -> uint8 so the layout has no padding and matches on both boards (same toolchain).
struct LoraStatus {
    uint32_t freqHz;      // the frequency being received
    uint32_t dutyUsedMs;   // transmit airtime spent in the last hour on this sub-band (the duty cycle)
    uint32_t dutyBudgetMs; // the airtime the sub-band allows in an hour (1 % = 36000)
    int8_t rssiNow;       // current instantaneous RSSI, dBm; 0 = no reading yet (just started; a real one is < 0)
    int8_t rssiFloor;     // rolling minimum over the window (the noise floor), dBm
    int8_t rssiPeak;      // rolling maximum over the window (peak activity), dBm
    int8_t sfRssi[6];     // Auto: RSSI last seen at SF 7..12 (0 = never seen on this frequency)
    uint8_t busyPct;      // share of recent samples above the noise floor, 0-100 (channel activity)
    uint8_t sf;           // the spreading factor 7-12, or 0 = Auto (sweeping the SFs)
    uint8_t curSf;        // Auto: the SF being listened on right now (sweep progress)
    uint8_t syncWord;     // the LoRa sync word used to decode
    uint8_t seenMask;     // Auto: bit i = a signal's preamble was seen at SF (7 + i)
    uint8_t decodedMask;  // Auto: bit i = it also decoded with the sync word at SF (7 + i)
    uint8_t present;      // 1 = the SX1262 answered on SPI
    uint8_t running;      // 1 = the receive mode is active
};

// CRC-8/SMBUS (poly 0x07, init 0x00) over `data`.
uint8_t crc8(const uint8_t* data, size_t n);

// Writes a full frame for (type, payload) into out. Returns its length, or 0 if it does not fit in
// cap or len is too large.
size_t encode(uint8_t type, const uint8_t* payload, uint8_t len, uint8_t* out, size_t cap);

// Incremental decoder: feed each received byte; feed() returns true the moment a valid frame is
// complete, then type(), payload() and length() describe it until the next feed().
class Parser {
public:
    void reset();
    bool feed(uint8_t b);

    uint8_t type() const { return type_; }
    const uint8_t* payload() const { return payload_; }
    uint8_t length() const { return len_; }
    // Frames dropped since the start: a body between two flags that did not check out (a byte lost or
    // changed on the wire, or bytes cut off). What the link loses, for its error count.
    uint32_t bad() const { return bad_; }

private:
    bool validate();                     // checks the collected body (len + crc), fills type_/len_/payload_
    bool collecting_ = false;            // seen the opening flag
    bool esc_ = false;                   // last body byte was the escape
    uint16_t n_ = 0;                     // bytes collected into buf_ (counts past the end to mark overflow)
    uint8_t buf_[2u + kMaxPayload + 1u]; // unstuffed body: type + len + payload + crc
    uint8_t type_ = 0;
    uint8_t len_ = 0;
    uint8_t payload_[kMaxPayload];
    uint32_t bad_ = 0;
};

}  // namespace mantis::link
