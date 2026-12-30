// Mantis - tool "link": the S3 <-> C5 inter-board UART link.
//
// The master (S3) sends a PING once a second; the slave (C5) answers PONG. Both count what they send
// and receive, so `link` on the console shows whether the two boards are talking. Framing is the
// host-tested mantis_link (flag + byte stuffing + crc8). This is the control channel; bulk frames
// (PCAP) will go over the shared SPI bus later. The pins and role come from the board profile
// (LinkDef); CapLink turns the tool on only where they are set.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <Arduino.h>
#include <HardwareSerial.h>
#include <SD.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/console.h"
#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "drivers/cc1101_radio.h"
#include "drivers/nrf24_radio.h"
#include "drivers/sdcard.h"
#include "drivers/sx1262_radio.h"
#include "hal/hal.h"
#include "mantis_link.h"
#include "mantis_version.h"
#include "tools/arpguard/arpguard.h"
#include "tools/arpmitm/arpmitm.h"
#include "tools/deauth/deauth.h"
#include "tools/eapol/eapol.h"
#include "tools/ethernet/ethernet.h"
#include "tools/ethhosts/ethhosts.h"
#include "tools/ethscan/ethscan.h"
#include "tools/hidden/hidden.h"
#include "tools/honeypot/honeypot.h"
#include "tools/link/link.h"
#include "tools/locate/locate.h"
#include "tools/lora/lora.h"
#include "tools/monitor/monitor.h"
#include "tools/mousejack/mousejack.h"
#include "tools/neighbor/neighbor.h"
#include "tools/nrf24/nrf24.h"
#include "tools/probes/probes.h"
#include "tools/pwnagotchi/pwnagotchi.h"
#include "tools/services/services.h"
#include "tools/signal/signal.h"
#include "tools/stations/stations.h"
#include "core/psram.h"
#include "tools/subghz/subghz.h"
#include "tools/wifiscan/wifiscan.h"

namespace mantis {

namespace {

constexpr uint8_t kCmdGetInfo = 0x01;   // Cmd payload[0]: "tell me your chip, heap and uptime"
constexpr uint8_t kCmdWifiList = 0x02;   // Cmd payload[0]: "scan Wi-Fi and stream me the networks"
constexpr uint8_t kCmdStations = 0x03;   // Cmd payload[0]: "track stations and stream me the devices"
constexpr uint8_t kCmdProbes = 0x04;     // Cmd payload[0]: "log probe requests and stream me the names"
constexpr uint8_t kCmdHidden = 0x05;     // Cmd payload[0]: "look for hidden networks and stream them"
constexpr uint8_t kCmdTrackStart = 0x06; // Cmd payload: [0]=id, [1..6]=bssid, [7]=channel: "track this AP's RSSI"
constexpr uint8_t kCmdTrackStop = 0x07;  // Cmd payload[0]: "stop tracking and free the radio"
constexpr uint8_t kCmdHoneypotStart = 0x08; // Cmd payload[0]: "put up the decoy AP and stream its clients"
constexpr uint8_t kCmdHoneypotStop = 0x09;  // Cmd payload[0]: "take the decoy down"
constexpr uint8_t kCmdCaptureStart = 0x0C; // Cmd payload: [0]=id [1]=channel (0 = hop): "capture and stream me the PCAP"
constexpr uint8_t kCmdCaptureStop = 0x0D;  // Cmd payload[0]: "stop the capture"
constexpr uint8_t kCmdDeauth = 0x0E;    // Cmd: [1..6]=bssid [7]=ch [8]=sec [9]=hasClient [10..15]=client
constexpr uint8_t kCmdHandshake = 0x0F; // Cmd: [1..6]=bssid [7]=ch [8]=kickSeconds
constexpr uint8_t kCmdAttackStop = 0x10; // Cmd payload[0]: "stop deauth/handshake"
constexpr uint8_t kCmdPwnStart = 0x11;  // Cmd: [1]=channel (0 = hop): "detect Pwnagotchi units, stream them"
constexpr uint8_t kCmdPwnStop = 0x12;   // Cmd payload[0]: "stop the Pwnagotchi detector"
constexpr uint8_t kCmdEapolStart = 0x13; // Cmd: [1]=channel (0 = hop): "sniff handshakes, stream the records"
constexpr uint8_t kCmdEapolStop = 0x14;  // Cmd payload[0]: "stop the handshake sniffer"
constexpr uint8_t kCmdEapolSave = 0x15;  // Cmd payload[0]: "generate the hc22000 and stream it to me"
constexpr uint8_t kCmdMonStart = 0x16;  // Cmd: [1]=band (1=2.4, 2=5 GHz): "monitor that band, stream the figures"
constexpr uint8_t kCmdMonStop = 0x17;   // Cmd payload[0]: "stop the monitor"
constexpr uint8_t kCmdMonClearAlerts = 0x18;  // Cmd payload[0]: "drop your alert list" (the Clear button)
constexpr uint8_t kCmdRestart = 0x19;   // Cmd payload[0]: "restart yourself" (dual-board Restart: C5 first)
constexpr uint8_t kCmdSleep = 0x1A;     // Cmd payload[0]: "deep-sleep yourself" (power off; wake via EN)
constexpr uint8_t kCmdEthUp = 0x1B;     // Cmd payload[0]: "bring your wired Ethernet up, reply the status"
constexpr uint8_t kCmdEthDown = 0x1C;   // Cmd payload[0]: "take your wired Ethernet down, reply the status"
constexpr uint8_t kCmdEthStatus = 0x1D; // Cmd payload[0]: "refresh and reply your wired Ethernet status"
constexpr uint8_t kCmdEthHosts = 0x1E;  // Cmd payload[0]: "ARP-sweep the wired subnet, stream me the hosts"
constexpr uint8_t kCmdEthScan = 0x1F;   // Cmd: [1..4]=host IP: "port-scan this host, stream me the open ports"
constexpr uint8_t kCmdServices = 0x20;  // Cmd payload[0]: "discover services on the wire, stream me them"
constexpr uint8_t kCmdArpStart = 0x21;  // Cmd payload[0]: "watch for ARP spoofing, stream me snapshots"
constexpr uint8_t kCmdArpStop = 0x22;   // Cmd payload[0]: "stop the ARP watch"
constexpr uint8_t kCmdArpClear = 0x23;  // Cmd payload[0]: "clear the ARP watch's alerts and bindings"
constexpr uint8_t kCmdNbrStart = 0x24;  // Cmd payload[0]: "listen for LLDP/CDP, stream me snapshots"
constexpr uint8_t kCmdNbrStop = 0x25;   // Cmd payload[0]: "stop the LLDP/CDP listen"
constexpr uint8_t kCmdMitmStart = 0x26; // Cmd: [1..4]=victim IP: "ARP-MITM this host, stream me snapshots"
constexpr uint8_t kCmdMitmStop = 0x27;  // Cmd payload[0]: "stop the ARP MITM, heal the caches"
constexpr uint8_t kCmdNrf24Start = 0x28; // Cmd payload[0]: "sweep 2.4 GHz (nRF24 RPD), stream me snapshots"
constexpr uint8_t kCmdNrf24Stop = 0x29;  // Cmd payload[0]: "stop the 2.4 GHz scanner"
constexpr uint8_t kCmdMouseStart = 0x2A; // Cmd payload[0]: "detect Mousejack dongles, stream me snapshots"
constexpr uint8_t kCmdMouseStop = 0x2B;  // Cmd payload[0]: "stop the Mousejack detector"
constexpr uint8_t kCmdMouseInject = 0x2C; // Cmd: [1..5]=address [6]=channel [7..]=keystroke text (ASCII)
constexpr uint8_t kCmdMouseCapStart = 0x2D; // Cmd payload[0]: "capture nRF24 packets, stream them to me"
constexpr uint8_t kCmdMouseCapStop = 0x2E;  // Cmd payload[0]: "stop the packet capture"
constexpr uint8_t kCmdGetDiag = 0x2F;   // Cmd payload[0]: "run a module self-check and reply a DiagReport"
constexpr uint8_t kCmdSubghzFreq = 0x30;   // Cmd: [1..4]=freq Hz LE: "set your CC1101 frequency, reply status"
constexpr uint8_t kCmdSubghzRssi = 0x31;   // Cmd payload[0]: "read RSSI at the current frequency, reply status"
constexpr uint8_t kCmdSubghzLearn = 0x32;  // Cmd: [1..4]=ms LE: "capture one OOK frame, reply status with the result"
constexpr uint8_t kCmdSubghzReplay = 0x33; // Cmd payload[0]: "replay your last capture, reply status"
constexpr uint8_t kCmdSubghzStatus = 0x34; // Cmd payload[0]: "reply your Sub-GHz status (present/version/freq/rssi)"
constexpr uint8_t kCmdSubghzScan = 0x35;   // Cmd payload[0]: "sweep the common Sub-GHz freqs, reply RSSI per band"
constexpr uint8_t kCmdSubghzGetCap = 0x36; // Cmd payload[0]: "stream me your last capture's edges (to save to SD)"
constexpr uint8_t kCmdSubghzPutCap = 0x37; // Cmd: [1,2]=offset LE, then edges(uint16 LE): "load these edges"
constexpr uint8_t kCmdLoraStart = 0x38;    // Cmd: [1..4]=freq Hz LE,[5]=SF (0=Auto),[6]=BW code,[7]=sync,[8]=preamble,[9]=CR 1-4,[10]=LDRO 0 auto/1 off/2 on,[11]=Auto sweep 0 listen/1 CAD hop: "receive LoRa, stream it"
constexpr uint8_t kCmdLoraStop = 0x39;     // Cmd payload[0]: "stop the LoRa receive, free the radio"
constexpr uint8_t kCmdLoraTx = 0x3A;       // Cmd: [1]=dBm (int8), [2..]=payload: "send this LoRa packet"
constexpr uint8_t kCmdLoraTxHead = 0x3B;   // Cmd: [1..]=the first bytes of a packet longer than one kCmdLoraTx holds (253)
constexpr uint8_t kCmdLoraBand = 0x3C;     // Cmd: [1..4]=first bin Hz LE,[5..8]=step Hz LE,[9]=bins,[10]=BW code,[11,12]=row ms LE: "sweep the band"

// A LoRa frame can be 255 bytes; one link frame holds 255 bytes of payload in all, so a long packet goes
// in two: its first bytes ahead (LoraPktHead / kCmdLoraTxHead), the rest in the usual frame.
constexpr uint8_t kLoraPktRoom = 251;      // payload bytes in one LoraPkt (after rssi, snr, crc, len)
constexpr uint8_t kLoraTxRoom = 253;       // payload bytes in one kCmdLoraTx (after the command and dBm)

link::Parser g_parser;
HardwareSerial* g_port = nullptr;  // the UART named by the board profile (not fixed to Serial1)
SemaphoreHandle_t g_txMutex = nullptr;  // one frame at a time: the capture task and the main loop share the UART
uint32_t g_lastPing = 0;  // when the master last sent a PING
uint32_t g_lastRx = 0;    // when a valid frame last arrived
uint32_t g_bootMs = 0;    // when linkBegin ran (master: to time the wake-the-C5 pulse)
bool g_peerWoke = false;  // master already pulsed the C5's EN once at boot (it was silent: a power-off wake)
uint32_t g_pingSent = 0;
uint32_t g_pingRecv = 0;
uint32_t g_pongRecv = 0;
uint32_t g_cmdRecv = 0;    // commands handled (the slave side)
linkota::Handler g_otaHandler = nullptr;  // gets the update's frames (both boards)
uint32_t g_baud = 0;  // the link's speed now: the board's own, or the update's fast one for a transfer
link::PeerInfo g_peerInfo {};  // the C5's hardware summary (master side), from the "get info" Resp
uint32_t g_peerInfoMs = 0;     // when it last arrived (0 = never)
link::DiagReport g_diag {};    // the C5's module self-check (master side), from a DiagInfo frame
uint32_t g_diagMs = 0;         // when it last arrived (0 = never)
link::EthStatus g_ethStatus {};  // the C5's wired-Ethernet status (master side), from an EthInfo frame
uint32_t g_ethStatusMs = 0;      // when it last arrived (0 = never)

link::SubghzStatus g_subghzStatus {};  // the C5's Sub-GHz (CC1101) status (master side), from a SubghzInfo frame
uint32_t g_subghzStatusMs = 0;         // when it last arrived (0 = never)
c5::SubghzScanResult g_subghzScan {};  // the C5's Sub-GHz frequency sweep (master side), from a SubghzScan frame
uint32_t g_subghzScanMs = 0;           // when it last arrived (0 = never)
PsramArray<uint16_t, subghztool::kMaxEdges> g_subghzCapBuf;  // the C5's capture edges (master side), from SubghzCapData, to save to SD
int g_subghzCapN = 0;                  // edges received so far / total after SubghzCapEnd
uint32_t g_subghzCapMs = 0;            // when the capture transfer last completed (0 = never)
link::LoraStatus g_loraStatus {};      // the C5's LoRa receive snapshot (master side), from a LoraSnap frame
uint32_t g_loraStatusMs = 0;           // when it last arrived (0 = never)
c5::LoraPktInfo g_loraPkts[8] {};      // the last few captured LoRa packets (master side), from LoraPkt frames
int g_loraPktN = 0, g_loraPktHead = 0; // ring fill / next write slot
uint32_t g_loraPktCount = 0;           // total captured packets received (master side)
uint32_t g_loraPktMs = 0;              // when the last one arrived (0 = never)
c5::LoraPacketSink g_loraSink = nullptr;  // master: gets every packet with its whole payload (the Logger)
c5::LoraBandSink g_bandSink = nullptr;     // master: gets every row of the band sweep (the Waterfall)
uint32_t g_loraBandSeq = 0;                // master: rows received
uint32_t g_lastBandSeq = 0;                // slave: the band row last streamed
uint32_t g_lastPktSeq = 0;             // slave: the packet sequence last streamed
uint32_t g_lastTxSeq = 0;              // slave: the transmit sequence last answered
uint8_t g_loraTxHead[4];               // slave: the first bytes of a long packet to send (kCmdLoraTxHead)
uint8_t g_loraTxHeadLen = 0;
uint8_t g_loraPktFirst[4];             // master: the first bytes of a long received packet (LoraPktHead)
uint8_t g_loraPktFirstLen = 0;
c5::LoraTxInfo g_loraTx {};            // master: the last LoRa send result from the C5
uint32_t g_loraTxSeq = 0;              // master: increments when one arrives
uint32_t g_ethHostsDoneMs = 0;   // when the C5's ARP sweep last finished (master side; 0 = never)
uint32_t g_ethScanDoneMs = 0;    // when the C5's wired port scan last finished (master side; 0 = never)
uint32_t g_servicesDoneMs = 0;   // when the C5's service discovery last finished (master side; 0 = never)
bool g_pendingServices = false;  // slave: an async service discovery is running; stream it when it ends
volatile uint32_t g_ethJobSeq = 0;  // master: EthJob frames received (a wired job on the C5 ended)
volatile uint8_t g_ethJobKind = 0;  // master: the last one's kind and result
volatile uint8_t g_ethJobResult = 0;
uint32_t g_lastArpSend = 0;      // slave: when the arpwatch snapshot was last pushed
uint32_t g_lastNbrSend = 0;      // slave: when the lldp snapshot was last pushed
uint32_t g_lastMitmSend = 0;     // slave: when the mitm snapshot was last pushed
uint32_t g_lastNrf24Send = 0;    // slave: when the 2.4 GHz scanner snapshot was last pushed
uint32_t g_lastMouseSend = 0;    // slave: when the Mousejack snapshot was last pushed
uint32_t g_lastLoraSend = 0;     // slave: when the LoRa monitor snapshot was last pushed
uint32_t g_wifiNets = 0;   // networks ingested from the C5's Wi-Fi scan (the master side)
bool g_c5Busy = false;         // a C5 scan/list request is in flight (for the UI spinner)
uint32_t g_c5BusyUntil = 0;    // safety deadline: clear the busy flag even if an End frame is missed
uint32_t g_wifiDoneMs = 0; // when the C5's Wi-Fi list last finished
uint32_t g_staDoneMs = 0;  // when the C5's station list last finished
uint32_t g_probeDoneMs = 0;
uint32_t g_hiddenDoneMs = 0;

void sendFrame(uint8_t type, const uint8_t* payload = nullptr, uint8_t len = 0) {
    uint8_t out[300];  // room for a stuffed max-size payload (command lines, output chunks)
    const size_t n = link::encode(type, payload, len, out, sizeof(out));
    if (n && g_port) {
        if (g_txMutex) xSemaphoreTake(g_txMutex, portMAX_DELAY);
        g_port->write(out, n);
        if (g_txMutex) xSemaphoreGive(g_txMutex);
    }
}

// An Output that sends whatever is written to it back over the link as RemoteOut chunks. The slave
// runs a command through the console with one of these, so the master sees the command's output.
class LinkOutput : public Output {
public:
    void write(const char* text) override {
        for (; *text != '\0'; ++text) {
            buf_[n_++] = *text;
            if (n_ >= sizeof(buf_)) flush();
        }
    }
    void flush() {
        if (n_ > 0) {
            sendFrame(link::RemoteOut, reinterpret_cast<const uint8_t*>(buf_), n_);
            n_ = 0;
        }
    }

private:
    char buf_[48];
    uint8_t n_ = 0;
};

// The capture sink on the slave: the capture task hands PCAP bytes here, we send them to the master
// as CapturePcap frames (chunked). sendFrame is serialised by g_txMutex, so this is safe from the task.
void captureSink(const uint8_t* data, size_t len) {
    while (len > 0) {
        const uint8_t chunk = len > 240 ? 240 : static_cast<uint8_t>(len);
        sendFrame(link::CapturePcap, data, chunk);
        data += chunk;
        len -= chunk;
    }
}

// The nRF24 packet-capture sink on the slave: the Mousejack detector hands each validated packet here;
// we stream it to the master as a MouseCapture frame (channel, payload length, the 32-byte capture).
void mouseCaptureSink(const uint8_t* buf, uint8_t channel, uint8_t payloadLen) {
    uint8_t p[34];
    p[0] = channel;
    p[1] = payloadLen;
    memcpy(p + 2, buf, 32);
    sendFrame(link::MouseCapture, p, sizeof(p));
}

File g_capFile;        // the master writes the streamed PCAP here
bool g_capOpen = false;
char g_capPath[64] = "";  // the path the master opened, for the Deauth screen to show

// Opens a fresh file on the master's SD to receive a stream (a PCAP, or an hc22000). False without a
// card. Recovers a stuck file (a previous CaptureEnd lost in a flood).
bool openStreamFile(const char* prefix, const char* ext) {
    if (g_capOpen) {
        g_capFile.flush();
        g_capFile.close();
        g_capOpen = false;
    }
    if (!sdcard::mount()) return false;
    if (!files::newPath(prefix, ext, g_capPath, sizeof(g_capPath))) return false;
    g_capFile = SD.open(g_capPath, FILE_WRITE);
    if (!g_capFile) return false;
    g_capOpen = true;
    return true;
}
bool openCaptureFile() { return openStreamFile("cap", "pcap"); }

// The nRF24 sniffer's capture file, separate from the PCAP stream so the two can never clash.
File g_nrfCapFile;
bool g_nrfCapOpen = false;
char g_nrfCapPath[64] = "";
uint32_t g_nrfCapCount = 0;

bool openNrfCaptureFile() {
    if (g_nrfCapOpen) {
        g_nrfCapFile.flush();
        g_nrfCapFile.close();
        g_nrfCapOpen = false;
    }
    if (!sdcard::mount()) return false;
    if (!files::newPathIn("nrf24", "sniff", "txt", g_nrfCapPath, sizeof(g_nrfCapPath))) return false;
    g_nrfCapFile = SD.open(g_nrfCapPath, FILE_WRITE);
    if (!g_nrfCapFile) return false;
    g_nrfCapOpen = true;
    g_nrfCapCount = 0;
    g_nrfCapFile.print("Mantis nRF24 capture\r\nch   len  address       payload (hex, 32 bytes raw)\r\n");
    return true;
}

// The LoRa sniffer's capture file: each demodulated packet logged with its RSSI, SNR, length and the
// full payload in hex, into /mantis/lora on the S3's SD card, for later analysis.
File g_loraCapFile;
bool g_loraCapOpen = false;
char g_loraCapPath[64] = "";
uint32_t g_loraCapCount = 0;

bool openLoraCaptureFile(const char* path) {
    if (g_loraCapOpen) {
        g_loraCapFile.flush();
        g_loraCapFile.close();
        g_loraCapOpen = false;
    }
    if (!sdcard::mount()) return false;
    SD.mkdir("/mantis");
    SD.mkdir("/mantis/lora");
    strlcpy(g_loraCapPath, path, sizeof(g_loraCapPath));
    SD.remove(g_loraCapPath);  // overwrite cleanly if the label already exists
    g_loraCapFile = SD.open(g_loraCapPath, FILE_WRITE);
    if (!g_loraCapFile) return false;
    g_loraCapOpen = true;
    g_loraCapCount = 0;
    g_loraCapFile.print("Mantis LoRa sniffer capture\r\nrssi  snr  crc  len  payload (hex)\r\n");
    // Also write the packets already on screen (the recent ring), oldest first, so Rec captures what the
    // user is looking at - not only packets that arrive after it is pressed (traffic is often bursty).
    // These use the on-screen payload (up to 48 bytes); packets arriving later are logged full.
    for (int k = 0; k < g_loraPktN; ++k) {
        const int idx = (g_loraPktHead - g_loraPktN + k + 16) % 8;  // oldest first
        const c5::LoraPktInfo& pk = g_loraPkts[idx];
        char line[160];
        int n = snprintf(line, sizeof(line), "%d %d %u %u ", pk.rssi, pk.snr, pk.crcOk, pk.len);
        uint8_t shown = pk.len < sizeof(pk.data) ? pk.len : static_cast<uint8_t>(sizeof(pk.data));
        for (uint8_t b = 0; b < shown && n + 3 < static_cast<int>(sizeof(line)); ++b)
            n += snprintf(line + n, sizeof(line) - static_cast<size_t>(n), "%02X", pk.data[b]);
        if (n + 2 < static_cast<int>(sizeof(line))) { line[n++] = '\r'; line[n++] = '\n'; }
        g_loraCapFile.write(reinterpret_cast<const uint8_t*>(line), static_cast<size_t>(n));
        ++g_loraCapCount;
    }
    return true;
}

// ---- the slave's radio commands ----
// Scans are NON-BLOCKING: handleCmd starts the tool and returns at once; the tool scans in the
// background (tools::loopAll polls it, and wifiscan uses an async scan), and checkScan() streams the
// table once the scan is in. This keeps the link responsive - navigating between screens never blocks
// the C5 or backs commands up (the bug that made several screens look dead).

uint8_t g_pendingScan = 0;  // the scan command running on the slave (0 = none)
uint32_t g_scanTarget = 0;  // kCmdWifiList: the pass count to wait for
uint32_t g_scanUntil = 0;   // the other scans: their deadline
bool g_tracking = false;    // the slave is locked on one AP, streaming RssiSample frames
uint32_t g_lastTrackSend = 0;  // when the slave last sent an RssiSample
uint32_t g_lastHoneypotSend = 0;  // when the slave last streamed the decoy's client list
uint32_t g_lastPwnSend = 0;       // when the slave last streamed the Pwnagotchi unit list
uint32_t g_lastEapolSend = 0;     // when the slave last streamed the handshake record list
uint32_t g_lastMonSend = 0;       // when the slave last streamed the Monitor figures
uint32_t g_lastMonAlertSend = 0;  // when the slave last streamed the alert list
uint32_t g_lastAttackSend = 0;    // when the slave last sent deauth/handshake progress
bool g_wasAttacking = false;      // deauth::busy() last turn, to detect the end
bool g_wasCapturing = false;      // capture::running() last turn, to close the master's file

void streamWifi() {
    for (int i = 0; i < wifiscan::count(); ++i) {
        const wifiscan::Network& nw = wifiscan::at(i);
        uint8_t p[48];
        memcpy(p, nw.bssid, 6);
        uint8_t k = 6;
        p[k++] = nw.channel;
        p[k++] = static_cast<uint8_t>(nw.rssi);
        p[k++] = nw.auth;
        p[k++] = nw.phy;
        p[k++] = nw.wps ? 1 : 0;
        for (const char* s = nw.ssid; *s != '\0' && k < sizeof(p); ++s) p[k++] = static_cast<uint8_t>(*s);
        sendFrame(link::WifiNet, p, k);
    }
    sendFrame(link::WifiEnd);
}

void streamStations() {
    for (int i = 0; i < stations::count(); ++i) {
        const stations::Station& s = stations::at(i);
        uint8_t p[48];
        memcpy(p, s.mac, 6);
        uint8_t k = 6;
        p[k++] = static_cast<uint8_t>(s.rssi);
        p[k++] = s.channel;
        p[k++] = s.hasAp ? 1 : 0;
        memcpy(p + k, s.bssid, 6);
        k += 6;
        for (const char* q = s.probe; *q != '\0' && k < sizeof(p); ++q) p[k++] = static_cast<uint8_t>(*q);
        sendFrame(link::StaInfo, p, k);
    }
    sendFrame(link::StaEnd);
}

void streamProbes() {
    for (int i = 0; i < probes::count(); ++i) {
        const probes::Probe& pr = probes::at(i);
        uint8_t p[48];
        const uint16_t reqs = pr.requests > 0xFFFF ? 0xFFFF : static_cast<uint16_t>(pr.requests);
        p[0] = static_cast<uint8_t>(reqs & 0xFF);
        p[1] = static_cast<uint8_t>(reqs >> 8);
        p[2] = pr.devices;
        p[3] = static_cast<uint8_t>(pr.bestRssi);
        p[4] = pr.channel;
        uint8_t k = 5;
        for (const char* q = pr.ssid; *q != '\0' && k < sizeof(p); ++q) p[k++] = static_cast<uint8_t>(*q);
        sendFrame(link::ProbeInfo, p, k);
    }
    sendFrame(link::ProbeEnd);
}

void streamHidden() {
    for (int i = 0; i < hidden::count(); ++i) {
        const hidden::Networks::Ap& a = hidden::at(i);
        uint8_t p[48];
        memcpy(p, a.bssid, 6);
        uint8_t k = 6;
        p[k++] = a.channel;
        p[k++] = a.revealed ? 1 : 0;
        for (const char* s = a.ssid; *s != '\0' && k < sizeof(p); ++s) p[k++] = static_cast<uint8_t>(*s);
        sendFrame(link::HiddenInfo, p, k);
    }
    sendFrame(link::HiddenEnd);
}

void streamHoneypot() {
    for (int i = 0; i < honeypot::count(); ++i) {
        const honeypot::Client& c = honeypot::at(i);
        uint8_t p[8];
        memcpy(p, c.mac, 6);
        p[6] = c.connects > 255 ? 255 : static_cast<uint8_t>(c.connects);
        p[7] = c.online ? 1 : 0;
        sendFrame(link::HoneypotInfo, p, sizeof(p));
    }
    const char* s = honeypot::ssid();  // the decoy's name rides the end marker
    sendFrame(link::HoneypotEnd, reinterpret_cast<const uint8_t*>(s), static_cast<uint8_t>(strlen(s)));
}

void streamPwnagotchi() {
    for (int i = 0; i < pwnagotchi::count(); ++i) {
        const pwnagotchi::Peers::Peer& pr = pwnagotchi::peer(i);
        uint8_t p[16 + 33 + 24];
        memcpy(p, pr.mac, 6);
        p[6] = pr.channel;
        p[7] = static_cast<uint8_t>(pr.rssi);
        memcpy(p + 8, &pr.pwndTot, 4);
        memcpy(p + 12, &pr.pwndRun, 4);
        uint8_t k = 16;
        for (const char* s = pr.name; *s != '\0' && k < 16 + 32; ++s) p[k++] = static_cast<uint8_t>(*s);
        p[k++] = 0;
        for (const char* s = pr.version; *s != '\0' && k < sizeof(p) - 1; ++s) p[k++] = static_cast<uint8_t>(*s);
        p[k++] = 0;
        sendFrame(link::PwnPeer, p, k);
    }
    sendFrame(link::PwnEnd);
}

void streamEapol() {
    for (int i = 0; i < eapol::captureCount(); ++i) {
        const eapol::Handshakes::Record& r = eapol::capture(i);
        uint8_t p[14 + 33];
        memcpy(p, r.ap, 6);
        memcpy(p + 6, r.sta, 6);
        p[12] = r.channel;
        p[13] = r.keyVersion;
        p[14] = static_cast<uint8_t>((r.hasPmkid ? 4 : 0) | (r.hasAnonce ? 2 : 0) | (r.hasM2 ? 1 : 0));
        uint8_t k = 15;
        for (const char* s = r.essid; *s != '\0' && k < sizeof(p); ++s) p[k++] = static_cast<uint8_t>(*s);
        sendFrame(link::EapolRec, p, k);
    }
    sendFrame(link::EapolEnd);
}

void put16(uint8_t* p, uint32_t v) {
    const uint16_t c = v > 65535 ? 65535 : static_cast<uint16_t>(v);
    p[0] = static_cast<uint8_t>(c & 0xFF);
    p[1] = static_cast<uint8_t>(c >> 8);
}

void streamMonStats() {
    const monitor::Rates r = monitor::rates();
    uint8_t p[18];
    put16(p + 0, r.total);
    put16(p + 2, r.mgmt);
    put16(p + 4, r.ctrl);
    put16(p + 6, r.data);
    put16(p + 8, r.beacons);
    put16(p + 10, r.probes);
    put16(p + 12, r.deauths);
    p[14] = monitor::channel();
    p[15] = static_cast<uint8_t>(monitor::currentBand());
    put16(p + 16, monitor::eapolCount());
    sendFrame(link::MonStats, p, sizeof(p));
}

void streamMonChan() {
    // Stream only the channels of the band the Monitor is on (1 = 2.4 GHz is ch 1-13, 2 = 5 GHz is
    // ch 36-165), so the S3 shows just that band's bars, not the whole 38-channel table.
    uint8_t p[1 + 40 * 3];
    const bool want5 = monitor::currentBand() == 2;
    const int total = monitor::channelCount();
    uint8_t k = 1, n = 0;
    for (int i = 0; i < total && n < 40; ++i) {
        const uint8_t ch = monitor::channelAt(i);
        if ((ch > 14) != want5) continue;
        p[k++] = ch;
        put16(p + k, monitor::channelRate(i));
        k += 2;
        ++n;
    }
    p[0] = n;
    sendFrame(link::MonChan, p, k);
}

void streamMonAlerts() {
    sendFrame(link::MonAlertBegin);
    for (int i = 0; i < monitor::alertCount(); ++i) {
        const monitor::Alert& a = monitor::alert(i);
        uint8_t p[16 + 33];
        p[0] = static_cast<uint8_t>(a.kind);
        p[1] = a.channel;
        memcpy(p + 2, a.mac, 6);
        memcpy(p + 8, a.mac2, 6);
        put16(p + 14, a.count);
        uint8_t k = 16;
        for (const char* s = a.ssid; *s != '\0' && k < sizeof(p); ++s) p[k++] = static_cast<uint8_t>(*s);
        sendFrame(link::MonAlert, p, k);
    }
}

void sendAttackStat() {
    const deauth::State st = deauth::state();
    // Plain deauth reports frames sent; a handshake (kicking/listening/just-finished) reports EAPOL,
    // so the master gets the final count even in the last frame before Idle.
    const uint32_t v = st == deauth::State::Deauth ? deauth::framesSent() : deauth::handshakeEapol();
    const uint32_t secs = deauth::secondsLeft();
    const uint8_t p[4] = {static_cast<uint8_t>(st), static_cast<uint8_t>(v & 0xFF),
                          static_cast<uint8_t>((v >> 8) & 0xFF), static_cast<uint8_t>(secs > 255 ? 255 : secs)};
    sendFrame(link::AttackStat, p, sizeof(p));
}

void stopScan() {
    switch (g_pendingScan) {
        case kCmdWifiList: wifiscan::stop(); break;
        case kCmdStations: stations::stop(); break;
        case kCmdProbes: probes::stop(); break;
        case kCmdHidden: hidden::stop(); break;
        default: break;
    }
    g_pendingScan = 0;
}

// Called on the slave every loop turn: stream the result once the running scan has finished.
void checkScan() {
    if (g_pendingScan == 0) return;
    if (g_pendingScan == kCmdWifiList) {
        if (wifiscan::passes() >= g_scanTarget) {
            streamWifi();
            stopScan();
        }
    } else if (millis() >= g_scanUntil) {
        if (g_pendingScan == kCmdStations) streamStations();
        else if (g_pendingScan == kCmdProbes) streamProbes();
        else if (g_pendingScan == kCmdHidden) streamHidden();
        stopScan();
    }
}

// The slave answers an Ethernet command with its current wired-link state (an EthInfo frame): the
// master mirrors it into its local ethernet::Link so the Ethernet screen renders the C5's W5500.
void sendEthStatus() {
    const ethernet::Link& l = ethernet::link();
    link::EthStatus es{};
    es.started = l.started ? 1 : 0;
    es.linkUp = l.linkUp ? 1 : 0;
    es.hasIp = l.hasIp ? 1 : 0;
    es.fullDuplex = l.fullDuplex ? 1 : 0;
    es.speedMbps = l.speedMbps;
    memcpy(es.ip, l.ip, 4);
    memcpy(es.gw, l.gw, 4);
    memcpy(es.mask, l.mask, 4);
    memcpy(es.dns, l.dns, 4);
    strncpy(es.mac, l.mac, sizeof(es.mac) - 1);
    sendFrame(link::EthInfo, reinterpret_cast<const uint8_t*>(&es), sizeof(es));
}

// The slave answers a Sub-GHz command with its CC1101 status (a SubghzInfo frame): present, version,
// frequency, RSSI, and the last capture's size and decoded fixed code. The master caches it for the
// Sub-GHz screens on the S3. `ok` is whether the command that triggered it (learn/replay) succeeded.
void sendSubghzStatus(uint8_t ok) {
    link::SubghzStatus s{};
    s.present = subghztool::present() ? 1 : 0;
    s.version = subghztool::version();
    s.freqHz = subghztool::freqHz();
    s.rssi = s.present ? static_cast<int8_t>(subghztool::rssiDbm()) : 0;
    s.capEdges = static_cast<uint16_t>(subghztool::captureLen());
    uint32_t code = 0;
    int bits = 0;
    if (subghztool::decodeLast(code, bits)) {
        s.code = code;
        s.bits = static_cast<uint8_t>(bits);
    }
    s.ok = ok;
    sendFrame(link::SubghzInfo, reinterpret_cast<const uint8_t*>(&s), sizeof(s));
}

// While a continuous Ethernet monitor runs on the slave, linkPoll pushes its snapshot ~1x a second;
// the master ingests it into the local tool, so the monitor's screen renders the C5's state unchanged.
void streamNeighbor() {
    uint8_t p[5 + sizeof(lldp::Neighbour)];
    const uint32_t fs = neighbor::framesSeen();
    p[0] = (uint8_t)(fs & 0xFF);
    p[1] = (uint8_t)(fs >> 8);
    p[2] = (uint8_t)(fs >> 16);
    p[3] = (uint8_t)(fs >> 24);
    p[4] = neighbor::has() ? 1 : 0;
    const lldp::Neighbour& n = neighbor::get();
    memcpy(p + 5, &n, sizeof(n));
    sendFrame(link::NbrSnap, p, sizeof(p));
}

void streamArpGuard() {
    arpguard::Alert a[8];
    const int n = arpguard::recentAlerts(a, 8);
    const int bindings = arpguard::bindingCount();
    const int total = arpguard::alertCount();
    uint8_t p[5 + 8 * 11];  // bindings(2) alertTotal(2) n(1) [ip[4] mac[6] kind]*n
    p[0] = (uint8_t)(bindings & 0xFF);
    p[1] = (uint8_t)(bindings >> 8);
    p[2] = (uint8_t)(total & 0xFF);
    p[3] = (uint8_t)(total >> 8);
    p[4] = (uint8_t)n;
    uint8_t k = 5;
    for (int i = 0; i < n; ++i) {
        memcpy(p + k, a[i].ip, 4);
        k += 4;
        memcpy(p + k, a[i].mac, 6);
        k += 6;
        p[k++] = a[i].kind;
    }
    sendFrame(link::ArpSnap, p, k);
}

void streamMitm() {
    uint8_t p[29];  // running(1) victimIp(4) victimMac(6) gwIp(4) gwMac(6) toGateway(4) toHost(4)
    p[0] = arpmitm::running() ? 1 : 0;
    memcpy(p + 1, arpmitm::victimIp(), 4);
    memcpy(p + 5, arpmitm::victimMac(), 6);
    memcpy(p + 11, arpmitm::gatewayIp(), 4);
    memcpy(p + 15, arpmitm::gatewayMac(), 6);
    const arpmitm::Stats& s = arpmitm::stats();
    memcpy(p + 21, &s.toGateway, 4);
    memcpy(p + 25, &s.toHost, 4);
    sendFrame(link::MitmSnap, p, sizeof(p));
}

void streamNrf24() {
    uint8_t p[1 + 4 + nrf24::kChannels];  // present(1) sweeps(4) level[126]
    p[0] = nrf24::present() ? 1 : 0;
    const uint32_t sw = nrf24::sweeps();
    p[1] = (uint8_t)(sw & 0xFF);
    p[2] = (uint8_t)(sw >> 8);
    p[3] = (uint8_t)(sw >> 16);
    p[4] = (uint8_t)(sw >> 24);
    const nrf24::Spectrum& s = nrf24::spectrum();
    for (int c = 0; c < nrf24::kChannels; ++c) p[5 + c] = s.level(c);
    sendFrame(link::Nrf24Snap, p, sizeof(p));
}

void streamMouse() {
    const mousejack::Registry& r = mousejack::registry();
    int n = r.count();
    if (n > mousejack::Registry::kMax) n = mousejack::Registry::kMax;
    uint8_t p[3 + mousejack::Registry::kMax * 9];  // present(1) channel(1) n(1) [addr[5] ch packets(2) maxLen]*n
    p[0] = mousejack::present() ? 1 : 0;
    p[1] = mousejack::channel();
    p[2] = (uint8_t)n;
    uint8_t k = 3;
    for (int i = 0; i < n; ++i) {
        const mousejack::Device& d = r.at(i);
        memcpy(p + k, d.address, 5);
        k += 5;
        p[k++] = d.channel;
        p[k++] = (uint8_t)(d.packets & 0xFF);
        p[k++] = (uint8_t)(d.packets >> 8);
        p[k++] = d.maxLen;
    }
    sendFrame(link::MouseSnap, p, k);
}

// While the LoRa receive mode runs on the slave, linkPoll pushes this snapshot ~4x a second; the master
// caches it for the Monitor and Sniffer screens on the S3 (c5::loraStatus()). It carries the energy
// figures and, when sweeping (sf == 0 / Auto), the per-SF scan result on this frequency.
void streamLora() {
    link::LoraStatus s{};
    s.freqHz = loratool::freqHz();
    s.dutyUsedMs = loratool::dutyUsedMs();
    s.dutyBudgetMs = loratool::dutyBudgetMs();
    s.rssiNow = static_cast<int8_t>(loratool::rssiNow());
    s.rssiFloor = static_cast<int8_t>(loratool::rssiFloor());
    s.rssiPeak = static_cast<int8_t>(loratool::rssiPeak());
    for (int i = 0; i < 6 && i < loratool::scanSfCount(); ++i) s.sfRssi[i] = loratool::scanSfRssi(i);
    s.busyPct = static_cast<uint8_t>(loratool::busyPct());
    s.sf = loratool::sf();
    s.curSf = loratool::scanCurSf();
    s.syncWord = loratool::sync();
    s.seenMask = static_cast<uint8_t>(loratool::scanSeenMask());
    s.decodedMask = static_cast<uint8_t>(loratool::scanDecodedMask());
    s.present = loratool::present() ? 1 : 0;
    s.running = loratool::running() ? 1 : 0;
    sendFrame(link::LoraSnap, reinterpret_cast<const uint8_t*>(&s), sizeof(s));
}

// Answer a LoRa send: result(1) airMs(2) waitMs(4), little endian.
void streamLoraTx(uint8_t result) {
    const uint32_t air = loratool::txAirMs(), wait = loratool::txWaitMs();
    const uint8_t p[7] = {result,
                          static_cast<uint8_t>(air), static_cast<uint8_t>(air >> 8),
                          static_cast<uint8_t>(wait), static_cast<uint8_t>(wait >> 8),
                          static_cast<uint8_t>(wait >> 16), static_cast<uint8_t>(wait >> 24)};
    sendFrame(link::LoraTx, p, sizeof(p));
}

// Stream the last row of the band sweep: n(1) sweeps(1) then each bin as -dBm (0 = no reading).
void streamLoraBand() {
    const uint8_t n = loratool::bandBins();
    const int8_t* r = loratool::bandRow();
    uint8_t p[2 + loratool::kBandMax];
    p[0] = n;
    const uint16_t sw = loratool::bandSweeps();
    p[1] = static_cast<uint8_t>(sw > 255 ? 255 : sw);
    for (uint8_t i = 0; i < n; ++i) p[2 + i] = (r[i] < 0 && r[i] > -128) ? static_cast<uint8_t>(-r[i]) : 0;
    sendFrame(link::LoraBand, p, static_cast<uint8_t>(2 + n));
}

// Stream one captured LoRa packet to the master: rssi(int8) snr(int8) crcOk(1) len(1) payload[len]. A packet
// longer than one frame holds sends its first bytes ahead in a LoraPktHead.
void streamLoraPkt() {
    const uint8_t len = loratool::pktLen();
    const uint8_t* data = loratool::pkt();
    const uint8_t head = len > kLoraPktRoom ? static_cast<uint8_t>(len - kLoraPktRoom) : 0;
    if (head) sendFrame(link::LoraPktHead, data, head);
    uint8_t p[4 + kLoraPktRoom];
    p[0] = static_cast<uint8_t>(loratool::pktRssi());
    p[1] = static_cast<uint8_t>(loratool::pktSnr());
    p[2] = loratool::pktCrcOk() ? 1 : 0;
    p[3] = len;
    memcpy(p + 4, data + head, len - head);
    sendFrame(link::LoraPkt, p, static_cast<uint8_t>(4 + len - head));
}

// Stream the discovered services to the master and end the list. Called from the loop once the C5's
// async discovery task has finished, so the link is not frozen for the ~40 s scan.
void streamServices() {
    for (int i = 0; i < services::count(); ++i) {
        const services::Service& s = services::at(i);
        uint8_t p[64];  // ip[4] port(2) kind\0 name\0
        memcpy(p, s.ip, 4);
        p[4] = (uint8_t)(s.port & 0xFF);
        p[5] = (uint8_t)(s.port >> 8);
        uint8_t k = 6;
        for (const char* c = s.kind; *c && k < 6 + 16; ++c) p[k++] = (uint8_t)*c;
        p[k++] = 0;
        for (const char* c = s.name; *c && k < 63; ++c) p[k++] = (uint8_t)*c;
        p[k++] = 0;
        sendFrame(link::EthSvc, p, k);
    }
    sendFrame(link::EthSvcEnd);
}

// ---- the wired jobs (slave) ----
// The master's wired commands (bring the link up, sweep the hosts, scan a host's ports, discover the
// services, start the LLDP or ARP watch) run here in short steps, from linkPoll: nothing may block it,
// or the pings go unanswered and the master sees the link down. Each job brings the Ethernet up if it
// is not and waits for a DHCP address, then runs, and ends with an EthJob frame (kind, result), so the
// master always learns why a job did not run. One job at a time.
constexpr uint32_t kWiredIpWaitMs = 10000;  // the link and a DHCP address, after the driver starts
enum : uint8_t { kWiredIdle, kWiredStart, kWiredWaitIp, kWiredRun, kWiredSettle };
struct WiredJob {
    uint8_t kind = 0;
    uint8_t phase = kWiredIdle;
    uint32_t since = 0;   // when the phase began
    uint32_t polled = 0;  // when the link state was last read
    uint8_t ip[4] = {};
};
WiredJob g_wired;

// A wired job's end for the master: EthJob (kind, result), then the end frame its proxy waits for.
void sendJobEnd(uint8_t kind, uint8_t result) {
    const uint8_t p[2] = {kind, result};
    sendFrame(link::EthJob, p, sizeof(p));
    if (kind == link::EthJobHosts) sendFrame(link::EthHostEnd);
    else if (kind == link::EthJobScan) sendFrame(link::EthScanEnd);
    else if (kind == link::EthJobServices && result != link::EthJobOk) sendFrame(link::EthSvcEnd);  // else when it ends
}

void wiredEnd(uint8_t result) {
    const uint8_t kind = g_wired.kind;
    g_wired = WiredJob{};
    char st[48];
    if (result == link::EthJobOk) {
        if (kind == link::EthJobHosts) {
            for (int i = 0; i < ethhosts::count(); ++i) {
                const ethhosts::Host& h = ethhosts::at(i);
                uint8_t p[10];
                memcpy(p, h.ip, 4);
                memcpy(p + 4, h.mac, 6);
                sendFrame(link::EthHost, p, sizeof(p));
            }
        } else if (kind == link::EthJobScan) {
            for (int i = 0; i < ethscan::openCount(); ++i) {
                const uint16_t port = ethscan::openAt(i);
                const uint8_t p[2] = {(uint8_t)(port & 0xFF), (uint8_t)(port >> 8)};
                sendFrame(link::EthPort, p, sizeof(p));
            }
        } else if (kind == link::EthJobServices) {
            services::startScan();  // on a task: the loop streams the services when it ends
            g_pendingServices = true;
        } else if (kind == link::EthJobLldp) {
            neighbor::start(st, sizeof(st));
            if (!neighbor::running()) result = link::EthJobNoChip;
        } else if (kind == link::EthJobArpWatch) {
            arpguard::start(st, sizeof(st));
            if (!arpguard::running()) result = link::EthJobNoChip;
        }
    }
    sendEthStatus();  // the wired state first, so the master's mirror follows (the status bar, leaving a page)
    sendJobEnd(kind, result);
}

void wiredStart(uint8_t kind, const uint8_t* ip) {
    if (g_wired.kind != 0) {
        sendJobEnd(kind, link::EthJobBusy);
        return;
    }
    if (kind == link::EthJobHosts) ethhosts::clear();  // never stream an old table
    if (kind == link::EthJobScan) ethscan::clearPorts();
    g_wired.kind = kind;
    g_wired.phase = kWiredStart;
    if (ip != nullptr) memcpy(g_wired.ip, ip, 4);
}

// The link was taken down, the master stopped the watch, or a radio took the bus, while a job was on.
void wiredStop(uint8_t result = link::EthJobStopped) {
    if (g_wired.kind == 0) return;
    if (g_wired.kind == link::EthJobHosts && g_wired.phase >= kWiredRun) ethhosts::sweepEnd();
    const uint8_t kind = g_wired.kind;
    g_wired = WiredJob{};
    sendJobEnd(kind, result);
}

void wiredRun() {
    char st[48];
    if (g_wired.kind == link::EthJobHosts) {
        if (!ethhosts::sweepBegin(st, sizeof(st))) wiredEnd(link::EthJobNoChip);
        else g_wired.phase = kWiredRun;
    } else if (g_wired.kind == link::EthJobScan) {
        if (!ethscan::scanBegin(g_wired.ip, st, sizeof(st))) wiredEnd(link::EthJobNoIp);
        else g_wired.phase = kWiredRun;
    } else {
        wiredEnd(link::EthJobOk);  // up, or a job that only needed the link: it starts in wiredEnd
    }
}

void wiredPoll(uint32_t now) {
    if (g_wired.kind == 0) return;
    if (g_wired.phase > kWiredStart && !ethernet::started()) {  // a radio tool took the shared bus back
        wiredStop(link::EthJobRadio);
        return;
    }
    switch (g_wired.phase) {
        case kWiredStart: {
            char st[48];
            if (!ethernet::started() && !ethernet::upBegin(st, sizeof(st))) {
                wiredEnd(link::EthJobNoChip);
                return;
            }
            g_wired.phase = kWiredWaitIp;
            g_wired.since = now;
            g_wired.polled = 0;
            return;
        }
        case kWiredWaitIp:
            if (now - g_wired.polled < 100) return;
            g_wired.polled = now;
            ethernet::refresh();
            if (ethernet::link().hasIp) {
                wiredRun();
            } else if (now - g_wired.since >= kWiredIpWaitMs) {
                wiredEnd(ethernet::link().linkUp ? link::EthJobNoIp : link::EthJobNoLink);
            }
            return;
        case kWiredRun:
            if (g_wired.kind == link::EthJobHosts) {
                if (ethhosts::sweepStep()) {
                    g_wired.phase = kWiredSettle;
                    g_wired.since = now;
                }
            } else if (g_wired.kind == link::EthJobScan) {
                if (ethscan::scanStep()) wiredEnd(link::EthJobOk);
            }
            return;
        case kWiredSettle:
            if (now - g_wired.since >= ethhosts::kSettleMs) {  // the last replies are in
                ethhosts::sweepEnd();
                wiredEnd(link::EthJobOk);
            }
            return;
        default:
            return;
    }
}

// The slave's module self-check, for the Diagnostics screen's C5 tab. Each module is asked again: the
// Wi-Fi driver is started, and the radios on the shared SPI bus (nRF24, CC1101, SX1262, W5500) are read
// back - but only while nothing holds that bus; while a tool or the wired link has it, the last answers
// stand (a radio in use answered when its tool took it). The screen asks every 2 s; the checks run at
// most every kDiagProbeMs, since they restart the Wi-Fi driver and take the W5500 out of reset.
// (Bluetooth is not listed: on Mantis it runs on the S3, and starting it here would take most of the
// C5's free memory.)
constexpr uint32_t kDiagProbeMs = 8000;

void sendDiag() {
    static uint32_t probedAt = 0;
    static bool probed = false;
    static bool wifiOk = false;
    static bool ethOk = false;
    const uint32_t now = millis();
    if (!probed || now - probedAt >= kDiagProbeMs) {
        probed = true;
        probedAt = now;
        wifiOk = wifiradio::selfTest();
        const bool busFree = !ethernet::started() && !nrf24radio::holding() && !cc1101radio::holding() &&
                             !sx1262radio::holding();
        if (busFree) {
            nrf24radio::probe();
            cc1101radio::probe();
            sx1262radio::probe();
        }
        if (ethernet::started()) ethOk = true;                    // the driver is talking to it
        else if (busFree) ethOk = ethernet::chipResponds();       // otherwise the last answer stands
    }
    link::DiagReport dr{};
    auto add = [&dr](const char* name, bool up) {
        if (dr.count >= sizeof(dr.items) / sizeof(dr.items[0])) return;
        strncpy(dr.items[dr.count].name, name, sizeof(dr.items[0].name) - 1);
        dr.items[dr.count].up = up ? 1 : 0;
        ++dr.count;
    };
    add("Wi-Fi", wifiOk);
    if (nrf24radio::available()) add("nRF24", nrf24radio::detected());
    if (cc1101radio::available()) add("Sub-GHz", cc1101radio::detected());
    if (sx1262radio::available()) add("LoRa", sx1262radio::detected());
    if (hal::has(hal::CapEthernet)) add("Ethernet", ethOk);
    sendFrame(link::DiagInfo, reinterpret_cast<const uint8_t*>(&dr), sizeof(dr));
}

// The slave answers a command. Scans start here (non-blocking) and are streamed by checkScan(); a new
// scan cancels any one already running, so rapid navigation never queues up on the C5.
void handleCmd(uint8_t cmd) {
    ++g_cmdRecv;
    if (cmd == kCmdGetInfo) {
        const hal::SystemInfo s = hal::systemInfo();
        link::PeerInfo pi{};
        strncpy(pi.model, s.model, sizeof(pi.model) - 1);
        strncpy(pi.firmware, MANTIS_VERSION_FULL, sizeof(pi.firmware) - 1);
        memcpy(pi.mac, s.mac, 6);
        pi.heapFreeKB = static_cast<uint32_t>(s.heapFreeBytes >> 10);
        pi.heapMinKB = static_cast<uint32_t>(s.heapMinFreeBytes >> 10);
        pi.uptimeS = static_cast<uint32_t>(s.uptimeMs / 1000);
        pi.revision = s.revision;
        pi.cpuMhz = static_cast<uint16_t>(s.cpuMhz);
        pi.flashMB = static_cast<uint16_t>(s.flashBytes >> 20);
        pi.psramMB = static_cast<uint16_t>(s.psramBytes >> 20);
        pi.cores = s.cores;
        pi.caps = static_cast<uint8_t>((hal::has(hal::CapWifi24) ? 1 : 0) |
                                       (hal::has(hal::CapWifi5) ? 2 : 0) | (hal::has(hal::CapBle) ? 4 : 0));
        sendFrame(link::Resp, reinterpret_cast<const uint8_t*>(&pi), sizeof(pi));
    } else if (cmd == kCmdGetDiag) {  // a module self-check of this (slave) board, for the Diagnostics screen
        sendDiag();
    } else if (cmd == kCmdWifiList) {
        stopScan();
        wifiscan::start();
        g_scanTarget = wifiscan::passes() + 1;  // one full pass; wifiscan latches the WPS IE whenever it lands
        g_pendingScan = cmd;
    } else if (cmd == kCmdStations) {
        stopScan();
        stations::start();
        g_scanUntil = millis() + 8000;
        g_pendingScan = cmd;
    } else if (cmd == kCmdProbes) {
        stopScan();
        probes::start();
        g_scanUntil = millis() + 8000;
        g_pendingScan = cmd;
    } else if (cmd == kCmdHidden) {
        stopScan();
        hidden::start();
        g_scanUntil = millis() + 8000;
        g_pendingScan = cmd;
    } else if (cmd == kCmdTrackStart) {
        const uint8_t* a = g_parser.payload();  // [0]=id, [1..6]=bssid, [7]=channel
        if (g_parser.length() >= 8) {
            stopScan();              // free the radio from any Wi-Fi scan
            signal::start(a + 1, a[7], "");
            g_tracking = true;
            g_lastTrackSend = 0;
        }
    } else if (cmd == kCmdTrackStop) {
        signal::stop();
        g_tracking = false;
    } else if (cmd == kCmdHoneypotStart) {
        honeypot::start();  // the slave runs the decoy locally (c5::available() is false here)
    } else if (cmd == kCmdHoneypotStop) {
        honeypot::stop();
    } else if (cmd == kCmdCaptureStart) {
        const uint8_t ch = g_parser.length() >= 2 ? g_parser.payload()[1] : 0;
        const bool eapol = g_parser.length() >= 3 && g_parser.payload()[2] != 0;
        if (ch != 0) monitor::lock(ch);
        else if (!monitor::running()) monitor::hop();  // keep the Monitor's band if it is already running
        capture::setEapolOnly(eapol);  // handshake mode: keep only EAPOL -> tiny, fits the link + C5 RAM
        char path[64];
        capture::start(path, sizeof(path));  // the sink (set at linkBegin) streams the PCAP to the master
    } else if (cmd == kCmdCaptureStop) {
        capture::stop();  // drains the ring: the sink sends the last frames; linkPoll sends CaptureEnd
        monitor::stop();
    } else if (cmd == kCmdDeauth) {
        const uint8_t* a = g_parser.payload();  // [1..6]=bssid [7]=ch [8]=sec [9]=hasClient [10..15]=client
        if (g_parser.length() >= 16) deauth::remoteKick(a + 1, a[7], a[9] ? a + 10 : nullptr, a[8]);
    } else if (cmd == kCmdHandshake) {
        const uint8_t* a = g_parser.payload();  // [1..6]=bssid [7]=ch [8]=kickSeconds
        if (g_parser.length() >= 9) {
            capture::setEapolOnly(true);  // keep the capture tiny: only the handshake frames
            deauth::remoteHandshake(a + 1, a[7], a[8]);
        }
    } else if (cmd == kCmdAttackStop) {
        deauth::stop();
    } else if (cmd == kCmdPwnStart) {
        const uint8_t ch = g_parser.length() >= 2 ? g_parser.payload()[1] : 0;
        if (ch != 0) pwnagotchi::startOn(ch);
        else pwnagotchi::start();
    } else if (cmd == kCmdPwnStop) {
        pwnagotchi::stop();
    } else if (cmd == kCmdEapolStart) {
        const uint8_t ch = g_parser.length() >= 2 ? g_parser.payload()[1] : 0;
        if (ch != 0) eapol::startOn(ch);
        else eapol::start();
    } else if (cmd == kCmdEapolStop) {
        eapol::stop();
    } else if (cmd == kCmdEapolSave) {
        static char line[2 * eapol::Handshakes::kMaxEapol + 256];  // one hc22000 line
        for (int i = 0; i < eapol::captureCount(); ++i) {
            const int n = eapol::Handshakes::toHc22000(eapol::capture(i), line, sizeof(line));
            if (n > 0) captureSink(reinterpret_cast<const uint8_t*>(line), static_cast<size_t>(n));
        }
        sendFrame(link::CaptureEnd);  // the master closes the hc22000 file
    } else if (cmd == kCmdMonStart) {
        const uint8_t b = g_parser.length() >= 2 ? g_parser.payload()[1] : 1;
        monitor::band(b);  // on the slave this sets the band locally
        monitor::start();
    } else if (cmd == kCmdMonStop) {
        monitor::stop();
    } else if (cmd == kCmdMonClearAlerts) {
        monitor::clearAlerts();  // the C5 drops its own list, so the next stream carries none
    } else if (cmd == kCmdRestart) {
        MLOGI("link", "restart requested by the master");
        delay(30);           // let the log line flush
        ESP.restart();       // the slave reboots first; the master follows (see restart())
    } else if (cmd == kCmdSleep) {
        MLOGI("link", "deep sleep requested by the master");
        if (hal::has(hal::CapNrf24)) {  // stop any 2.4 GHz tool so the nRF24 is not left receiving
            nrf24::stop();              // drops CE (Standby-I) and frees the shared SPI bus
            mousejack::stop();
        }
        if (hal::has(hal::CapEthernet)) {  // power the W5500 down before we sleep
            ethernet::down();              // stop the driver and free its SPI
            const int8_t rst = hal::board().ethernet.rst;
            const gpio_num_t g = static_cast<gpio_num_t>(rst);
            if (rst != hal::kNoPin && rtc_gpio_is_valid_gpio(g)) {
                // Hold RST low through deep sleep on this RTC pad, keeping the W5500 in its lowest
                // power (reset). The hold clears when the master resets the C5 to wake it.
                rtc_gpio_init(g);
                rtc_gpio_set_direction(g, RTC_GPIO_MODE_OUTPUT_ONLY);
                rtc_gpio_set_level(g, 0);
                rtc_gpio_hold_en(g);
            } else if (rst != hal::kNoPin) {
                pinMode(static_cast<uint8_t>(rst), OUTPUT);
                digitalWrite(static_cast<uint8_t>(rst), LOW);
                gpio_hold_en(g);
            }
        }
        delay(30);
        esp_deep_sleep_start();  // wakes only when the master pulses this board's EN line (see wake())
    } else if (cmd == kCmdEthUp) {
        wiredStart(link::EthJobUp, nullptr);  // in steps from linkPoll: the driver, then DHCP
    } else if (cmd == kCmdEthDown) {
        wiredStop();
        ethernet::down();
        sendEthStatus();
    } else if (cmd == kCmdEthStatus) {
        ethernet::refresh();
        sendEthStatus();
    } else if (cmd == kCmdEthHosts) {
        wiredStart(link::EthJobHosts, nullptr);
    } else if (cmd == kCmdEthScan) {
        if (g_parser.length() >= 5) wiredStart(link::EthJobScan, g_parser.payload() + 1);  // [1..4] = host IP
        else sendJobEnd(link::EthJobScan, link::EthJobStopped);
    } else if (cmd == kCmdServices) {
        wiredStart(link::EthJobServices, nullptr);  // the discovery itself then runs on a task
    } else if (cmd == kCmdNbrStart) {
        wiredStart(link::EthJobLldp, nullptr);
    } else if (cmd == kCmdNbrStop) {
        if (g_wired.kind == link::EthJobLldp) wiredStop();
        neighbor::stop();
    } else if (cmd == kCmdArpStart) {
        wiredStart(link::EthJobArpWatch, nullptr);
    } else if (cmd == kCmdArpStop) {
        if (g_wired.kind == link::EthJobArpWatch) wiredStop();
        arpguard::stop();
    } else if (cmd == kCmdArpClear) {
        arpguard::clear();
    } else if (cmd == kCmdMitmStart) {
        const uint8_t* a = g_parser.payload();  // [1..4] = victim IP
        if (g_parser.length() >= 5) {
            char st[48];
            arpmitm::start(a + 1, st, sizeof(st));
        }
    } else if (cmd == kCmdMitmStop) {
        char st[48];
        arpmitm::stop(st, sizeof(st));
    } else if (cmd == kCmdNrf24Start) {
        nrf24::start();  // takes the shared SPI host (brings the W5500 down); streamed by linkPoll
    } else if (cmd == kCmdNrf24Stop) {
        nrf24::stop();
    } else if (cmd == kCmdMouseStart) {
        mousejack::start();
    } else if (cmd == kCmdMouseStop) {
        mousejack::stop();
    } else if (cmd == kCmdMouseInject) {
        const uint8_t* a = g_parser.payload();  // [1..5]=address [6]=channel [7..]=ASCII text
        if (g_parser.length() >= 7) {
            char text[49];
            const int n = g_parser.length() - 7;
            const int m = n > 48 ? 48 : n;
            memcpy(text, a + 7, static_cast<size_t>(m));
            text[m] = '\0';
            mousejack::inject(a + 1, a[6], text);
        }
    } else if (cmd == kCmdMouseCapStart) {
        if (!mousejack::running()) mousejack::start();  // the detector must run to capture
        mousejack::setCapturing(true);
    } else if (cmd == kCmdMouseCapStop) {
        mousejack::setCapturing(false);
    } else if (cmd == kCmdSubghzFreq) {
        const uint8_t* p = g_parser.payload();
        if (g_parser.length() >= 5) {
            const uint32_t hz = static_cast<uint32_t>(p[1]) | (static_cast<uint32_t>(p[2]) << 8) |
                                (static_cast<uint32_t>(p[3]) << 16) | (static_cast<uint32_t>(p[4]) << 24);
            subghztool::setFreqHz(hz);
        }
        sendSubghzStatus(1);
    } else if (cmd == kCmdSubghzRssi || cmd == kCmdSubghzStatus) {
        sendSubghzStatus(1);
    } else if (cmd == kCmdSubghzLearn) {
        const uint8_t* p = g_parser.payload();
        uint32_t ms = 5000;
        if (g_parser.length() >= 5)
            ms = static_cast<uint32_t>(p[1]) | (static_cast<uint32_t>(p[2]) << 8) |
                 (static_cast<uint32_t>(p[3]) << 16) | (static_cast<uint32_t>(p[4]) << 24);
        if (ms > 8000) ms = 8000;  // cap so the link is not held silent for too long
        const int n = subghztool::learn(ms);  // blocks until a frame or the timeout (returns early on capture)
        sendSubghzStatus(n > 0 ? 1 : 0);
    } else if (cmd == kCmdSubghzReplay) {
        const bool ok = subghztool::transmit();  // replay the last capture (raw), a few times
        sendSubghzStatus(ok ? 1 : 0);
    } else if (cmd == kCmdSubghzScan) {
        uint32_t f[16];
        int8_t r[16];
        const int n = subghztool::scan(f, r, 16);  // sweep the common bands, read RSSI at each (~tens of ms)
        uint8_t p[1 + 16 * 5];
        p[0] = static_cast<uint8_t>(n);
        int k = 1;
        for (int i = 0; i < n; ++i) {
            p[k++] = static_cast<uint8_t>(f[i]);
            p[k++] = static_cast<uint8_t>(f[i] >> 8);
            p[k++] = static_cast<uint8_t>(f[i] >> 16);
            p[k++] = static_cast<uint8_t>(f[i] >> 24);
            p[k++] = static_cast<uint8_t>(r[i]);
        }
        sendFrame(link::SubghzScan, p, static_cast<uint8_t>(k));
    } else if (cmd == kCmdSubghzGetCap) {
        const int n = subghztool::captureLen();
        const uint16_t* d = subghztool::captureData();
        for (int sent = 0; sent < n;) {
            int chunk = n - sent;
            if (chunk > 120) chunk = 120;  // 120 edges * 2 + 2 offset = 242 bytes <= 255
            uint8_t p[2 + 120 * 2];
            p[0] = static_cast<uint8_t>(sent & 0xFF);
            p[1] = static_cast<uint8_t>((sent >> 8) & 0xFF);
            for (int i = 0; i < chunk; ++i) {
                p[2 + i * 2] = static_cast<uint8_t>(d[sent + i] & 0xFF);
                p[2 + i * 2 + 1] = static_cast<uint8_t>((d[sent + i] >> 8) & 0xFF);
            }
            sendFrame(link::SubghzCapData, p, static_cast<uint8_t>(2 + chunk * 2));
            sent += chunk;
        }
        const uint8_t e[2] = {static_cast<uint8_t>(n & 0xFF), static_cast<uint8_t>((n >> 8) & 0xFF)};
        sendFrame(link::SubghzCapEnd, e, 2);
    } else if (cmd == kCmdSubghzPutCap) {
        const uint8_t* p = g_parser.payload();
        if (g_parser.length() >= 3) {
            const int offset = p[1] | (p[2] << 8);
            int nedges = (g_parser.length() - 3) / 2;
            if (nedges > 120) nedges = 120;
            uint16_t edges[120];
            for (int i = 0; i < nedges; ++i)
                edges[i] = static_cast<uint16_t>(p[3 + i * 2] | (p[3 + i * 2 + 1] << 8));
            subghztool::loadCapture(offset, edges, nedges);
        }
    } else if (cmd == kCmdLoraStart) {
        const uint8_t* p = g_parser.payload();
        if (g_parser.length() >= 8) {
            const uint32_t hz = static_cast<uint32_t>(p[1]) | (static_cast<uint32_t>(p[2]) << 8) |
                                (static_cast<uint32_t>(p[3]) << 16) | (static_cast<uint32_t>(p[4]) << 24);
            g_lastPktSeq = 0;
            const uint8_t pre = g_parser.length() >= 9 ? p[8] : 8;  // the preamble (older masters: 8)
            const uint8_t cr = g_parser.length() >= 10 ? p[9] : 1;     // the coding rate (older masters: 4/5)
            const uint8_t ldro = g_parser.length() >= 11 ? p[10] : 0;  // low data rate optimisation (0 = auto)
            const uint8_t sweep = g_parser.length() >= 12 ? p[11] : 0;  // Auto: listen (0) or the CAD hop (1)
            g_loraTxHeadLen = 0;
            loratool::start(hz, p[5], p[6], p[7], pre, cr, ldro, sweep);  // sf (0=Auto), bw code, sync; takes the shared SPI host
        }
    } else if (cmd == kCmdLoraBand) {
        const uint8_t* p = g_parser.payload();
        if (g_parser.length() >= 13) {
            const uint32_t first = static_cast<uint32_t>(p[1]) | (static_cast<uint32_t>(p[2]) << 8) |
                                   (static_cast<uint32_t>(p[3]) << 16) | (static_cast<uint32_t>(p[4]) << 24);
            const uint32_t step = static_cast<uint32_t>(p[5]) | (static_cast<uint32_t>(p[6]) << 8) |
                                  (static_cast<uint32_t>(p[7]) << 16) | (static_cast<uint32_t>(p[8]) << 24);
            g_lastBandSeq = loratool::bandSeq();
            loratool::startBand(first, step, p[9], p[10], static_cast<uint16_t>(p[11] | (p[12] << 8)));
        }
    } else if (cmd == kCmdLoraStop) {
        loratool::stop();
    } else if (cmd == kCmdLoraTxHead) {  // the first bytes of a long packet: the kCmdLoraTx that follows has the rest
        const uint8_t n = static_cast<uint8_t>(g_parser.length() - 1);
        g_loraTxHeadLen = n <= sizeof(g_loraTxHead) ? n : 0;
        if (g_loraTxHeadLen) memcpy(g_loraTxHead, g_parser.payload() + 1, g_loraTxHeadLen);
    } else if (cmd == kCmdLoraTx) {
        const uint8_t* p = g_parser.payload();
        if (g_parser.length() >= 3) {
            uint8_t whole[255];
            const uint8_t* data = p + 2;
            size_t len = g_parser.length() - 2;
            if (g_loraTxHeadLen && g_loraTxHeadLen + len <= sizeof(whole)) {  // a long packet: put it back together
                memcpy(whole, g_loraTxHead, g_loraTxHeadLen);
                memcpy(whole + g_loraTxHeadLen, data, len);
                data = whole;
                len += g_loraTxHeadLen;
            }
            g_loraTxHeadLen = 0;
            const loratool::TxResult r = loratool::send(data, static_cast<uint8_t>(len), static_cast<int8_t>(p[1]));
            if (r == loratool::TxResult::Busy) streamLoraTx(static_cast<uint8_t>(r));  // no sequence step for it
        }
    }
}

// Pull the peer board's EN low for a moment, then release it to high-Z (the peer's own pull-up takes
// EN back high). Resets a running peer, or wakes one from deep sleep - where the link is dead, so the
// EN line is the only way back. Master only (resetPeer is kNoPin on the slave).
void pulsePeerReset() {
    const int8_t pin = hal::board().link.resetPeer;
    if (pin == hal::kNoPin) return;
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
    delay(20);              // EN low long enough to reset the peer
    pinMode(pin, INPUT);    // release: high-Z, the peer's pull-up runs it again
}

void linkBegin() {
    const hal::LinkDef& l = hal::board().link;
    static HardwareSerial uart(l.uart);  // the GPS holds UART1 on the S3, so the link uses UART2 there
    g_port = &uart;
    // Room for a few whole frames between two passes of the loop (an update's pieces are ~250 bytes and a
    // flash erase can hold the loop up for tens of milliseconds); the default is 256 bytes. The master takes
    // a whole burst of an update's pieces at the link's fast speed (see linkota::setBaud): 16 of them.
    g_port->setRxBufferSize(l.master ? 4096 : 1024);
    g_port->begin(l.baud, SERIAL_8N1, l.rx, l.tx);
    // The receive interrupt when 32 bytes wait in the chip's 128-byte FIFO, not 120 (the core's default):
    // 8 bytes of room were 87 us at the update's 921600 baud, and the S3 drawing its screen held the
    // interrupt longer than that - pieces were lost. 96 bytes of room: about 1 ms at 921600, 8 ms at 115200.
    g_port->setRxFIFOFull(32);
    g_baud = l.baud;
    g_parser.reset();
    g_bootMs = millis();
    if (l.master && l.resetPeer != hal::kNoPin)
        pinMode(l.resetPeer, INPUT);  // high-Z: the C5's EN pull-up runs it; we only pulse LOW to reset
    if (g_txMutex == nullptr) g_txMutex = xSemaphoreCreateMutex();
    if (!l.master) capture::setSink(&captureSink);  // on the C5 the capture streams to the master
    if (!l.master) mousejack::setPacketSink(&mouseCaptureSink);  // nRF24 packet capture streams too

    MLOGI("link", "%s on uart%u tx=%d rx=%d @ %lu", l.master ? "master" : "slave",
          static_cast<unsigned>(l.uart), l.tx, l.rx, static_cast<unsigned long>(l.baud));
}

// How often the link is read (the main loop's pace): the time between two linkPoll calls, on average and at
// the longest since the last `link`. A frame waits that long in the receive buffer before it is handled.
uint32_t g_pollLast = 0, g_pollCount = 0, g_pollSum = 0, g_pollMax = 0;

void linkPoll() {
    const hal::LinkDef& l = hal::board().link;
    const uint32_t now = millis();
    if (g_pollLast != 0) {
        const uint32_t gap = now - g_pollLast;
        g_pollSum += gap;
        ++g_pollCount;
        if (gap > g_pollMax) g_pollMax = gap;
    }
    g_pollLast = now;
    if (l.master && now - g_lastPing >= 1000) {
        g_lastPing = now;
        sendFrame(link::Ping);
        ++g_pingSent;
    }
    // If the C5 is silent a few seconds after boot and we can reach its EN, it is probably in deep
    // sleep from a power-off: pulse EN once to wake it. A C5 that is merely booting answers before this.
    if (l.master && l.resetPeer != hal::kNoPin && !g_peerWoke && g_lastRx == 0 && now - g_bootMs > 3000) {
        MLOGI("link", "C5 silent at boot: pulsing EN to wake it from deep sleep");
        pulsePeerReset();
        g_peerWoke = true;
    }
    if (!l.master) {
        checkScan();  // the slave streams a scan the moment it completes
        wiredPoll(now);  // the wired job in progress, one short step at a time
        if (g_tracking && now - g_lastTrackSend >= 250) {  // and an RSSI sample ~4x a second
            g_lastTrackSend = now;
            const uint8_t s[2] = {static_cast<uint8_t>(signal::lastRaw()),
                                  static_cast<uint8_t>(signal::heard() ? 1 : 0)};
            sendFrame(link::RssiSample, s, 2);
        }
        if (honeypot::running() && now - g_lastHoneypotSend >= 1000) {  // and the decoy's client list ~1x a second
            g_lastHoneypotSend = now;
            streamHoneypot();
        }
        if (pwnagotchi::running() && now - g_lastPwnSend >= 1000) {  // the Pwnagotchi units ~1x a second
            g_lastPwnSend = now;
            streamPwnagotchi();
        }
        if (eapol::running() && now - g_lastEapolSend >= 1000) {  // the handshake records ~1x a second
            g_lastEapolSend = now;
            streamEapol();
        }
        if (monitor::running() && now - g_lastMonSend >= 500) {  // Monitor figures ~2x a second
            g_lastMonSend = now;
            streamMonStats();
            streamMonChan();
        }
        if (monitor::running() && now - g_lastMonAlertSend >= 2000) {  // the alert list ~every 2 s
            g_lastMonAlertSend = now;
            streamMonAlerts();
        }
        if (neighbor::running() && now - g_lastNbrSend >= 1000) {  // the LLDP/CDP snapshot ~1x a second
            g_lastNbrSend = now;
            streamNeighbor();
        }
        if (arpguard::running() && now - g_lastArpSend >= 1000) {  // the arpwatch snapshot ~1x a second
            g_lastArpSend = now;
            streamArpGuard();
        }
        if (arpmitm::running() && now - g_lastMitmSend >= 1000) {  // the MITM snapshot ~1x a second
            g_lastMitmSend = now;
            streamMitm();
        }
        if (nrf24::running() && now - g_lastNrf24Send >= 1000) {  // the 2.4 GHz scanner snapshot ~1x a second
            g_lastNrf24Send = now;
            streamNrf24();
        }
        if (mousejack::running() && now - g_lastMouseSend >= 1000) {  // the Mousejack snapshot ~1x a second
            g_lastMouseSend = now;
            streamMouse();
        }
        if (loratool::running() && now - g_lastLoraSend >= 250) {  // the LoRa receive snapshot ~4x a second
            g_lastLoraSend = now;
            streamLora();
        }
        if (loratool::txSeq() != g_lastTxSeq) {  // a LoRa send ended (sent, refused or failed): answer it
            g_lastTxSeq = loratool::txSeq();
            streamLoraTx(static_cast<uint8_t>(loratool::txResult()));
        }
        if (loratool::banding() && loratool::bandSeq() != g_lastBandSeq) {  // a new row of the band sweep
            g_lastBandSeq = loratool::bandSeq();
            streamLoraBand();
        }
        if (loratool::running() && loratool::pktSeq() != g_lastPktSeq) {  // a new captured packet (fixed SF)
            g_lastPktSeq = loratool::pktSeq();
            streamLoraPkt();
        }
        if (g_pendingServices && !services::scanBusy()) {  // the async service discovery finished: stream it
            g_pendingServices = false;
            streamServices();
        }
        if (deauth::busy() && now - g_lastAttackSend >= 400) {  // deauth/handshake progress ~2x a second
            g_lastAttackSend = now;
            sendAttackStat();
        }
        if (g_wasAttacking && !deauth::busy()) sendAttackStat();  // the final state (Idle): it finished
        g_wasAttacking = deauth::busy();
        const bool capNow = capture::running();  // capture ended -> the master may close the file
        if (g_wasCapturing && !capNow) sendFrame(link::CaptureEnd);
        g_wasCapturing = capNow;
    }
    // What has arrived, read a block at a time: a byte at a time costs two driver calls per byte, which
    // held a burst of the update's pieces (3.4 KB at 921600 baud, 37 ms on the wire) to 129 ms.
    uint8_t rx[256];
    size_t rxN = 0, rxI = 0;
    for (;;) {
        if (rxI == rxN) {
            const int avail = g_port ? g_port->available() : 0;
            if (avail <= 0) break;
            rxN = g_port->read(rx, static_cast<size_t>(avail) < sizeof(rx) ? static_cast<size_t>(avail) : sizeof(rx));
            rxI = 0;
            if (rxN == 0) break;
        }
        if (g_parser.feed(rx[rxI++])) {
            g_lastRx = now;
            const uint8_t t = g_parser.type();
            if (t == link::Ping) {
                ++g_pingRecv;
                if (!l.master) sendFrame(link::Pong);  // the slave answers every ping
            } else if (t == link::Pong) {
                ++g_pongRecv;
            } else if (t == link::Ota) {  // the update over the air, both ways (see mantis_otalink.h)
                if (g_otaHandler && g_parser.length() >= 1)
                    g_otaHandler(g_parser.payload(), static_cast<uint8_t>(g_parser.length()));
            } else if (t == link::Cmd) {
                if (g_parser.length() >= 1) handleCmd(g_parser.payload()[0]);  // the slave executes it
            } else if (t == link::Resp) {
                if (g_parser.length() == sizeof(link::PeerInfo)) {  // the C5's hardware summary
                    memcpy(&g_peerInfo, g_parser.payload(), sizeof(g_peerInfo));
                    g_peerInfoMs = now;
                }
            } else if (t == link::DiagInfo && l.master) {  // the C5's module self-check
                if (g_parser.length() == sizeof(link::DiagReport)) {
                    memcpy(&g_diag, g_parser.payload(), sizeof(g_diag));
                    g_diagMs = now;
                }
            } else if (t == link::EthInfo && l.master) {  // the C5's wired-Ethernet status
                if (g_parser.length() == sizeof(link::EthStatus)) {
                    memcpy(&g_ethStatus, g_parser.payload(), sizeof(g_ethStatus));
                    g_ethStatusMs = now;
                }
            } else if (t == link::SubghzInfo && l.master) {  // the C5's Sub-GHz (CC1101) status
                if (g_parser.length() == sizeof(link::SubghzStatus)) {
                    memcpy(&g_subghzStatus, g_parser.payload(), sizeof(g_subghzStatus));
                    g_subghzStatusMs = now;
                }
            } else if (t == link::SubghzScan && l.master) {  // the C5's Sub-GHz frequency sweep
                const uint8_t* p = g_parser.payload();
                const uint8_t n = g_parser.length() >= 1 ? p[0] : 0;
                if (n <= 16 && g_parser.length() >= 1u + static_cast<uint32_t>(n) * 5u) {
                    g_subghzScan.count = n;
                    int k = 1;
                    for (int i = 0; i < n; ++i) {
                        g_subghzScan.freq[i] = static_cast<uint32_t>(p[k]) |
                                               (static_cast<uint32_t>(p[k + 1]) << 8) |
                                               (static_cast<uint32_t>(p[k + 2]) << 16) |
                                               (static_cast<uint32_t>(p[k + 3]) << 24);
                        g_subghzScan.rssi[i] = static_cast<int8_t>(p[k + 4]);
                        k += 5;
                    }
                    g_subghzScanMs = now;
                }
            } else if (t == link::SubghzCapData && l.master) {  // a chunk of the C5's capture edges
                const uint8_t* p = g_parser.payload();
                if (g_parser.length() >= 3) {
                    const int offset = p[0] | (p[1] << 8);
                    const int nedges = (g_parser.length() - 2) / 2;
                    for (int i = 0; i < nedges && offset + i < subghztool::kMaxEdges; ++i)
                        g_subghzCapBuf[offset + i] =
                            static_cast<uint16_t>(p[2 + i * 2] | (p[2 + i * 2 + 1] << 8));
                }
            } else if (t == link::SubghzCapEnd && l.master) {  // the capture transfer is complete
                const uint8_t* p = g_parser.payload();
                int n = g_parser.length() >= 2 ? (p[0] | (p[1] << 8)) : 0;
                if (n > subghztool::kMaxEdges) n = subghztool::kMaxEdges;
                g_subghzCapN = n;
                g_subghzCapMs = now;
            } else if (t == link::LoraSnap && l.master) {  // the C5's LoRa activity-monitor snapshot
                if (g_parser.length() == sizeof(link::LoraStatus)) {
                    memcpy(&g_loraStatus, g_parser.payload(), sizeof(g_loraStatus));
                    g_loraStatusMs = now;
                }
            } else if (t == link::LoraTx && l.master) {  // the end of a LoRa send on the C5
                const uint8_t* p = g_parser.payload();
                if (g_parser.length() >= 7) {
                    g_loraTx.result = p[0];
                    g_loraTx.airMs = static_cast<uint32_t>(p[1]) | (static_cast<uint32_t>(p[2]) << 8);
                    g_loraTx.waitMs = static_cast<uint32_t>(p[3]) | (static_cast<uint32_t>(p[4]) << 8) |
                                      (static_cast<uint32_t>(p[5]) << 16) | (static_cast<uint32_t>(p[6]) << 24);
                    ++g_loraTxSeq;
                }
            } else if (t == link::LoraBand && l.master) {  // a row of the Waterfall's band sweep
                const uint8_t* p = g_parser.payload();
                const uint8_t n = g_parser.length() >= 2 ? p[0] : 0;
                if (n > 0 && g_parser.length() >= 2 + n) {
                    int8_t dbm[255];
                    for (uint8_t i = 0; i < n; ++i) dbm[i] = p[2 + i] ? static_cast<int8_t>(-p[2 + i]) : -128;
                    ++g_loraBandSeq;
                    if (g_bandSink != nullptr) g_bandSink(dbm, n, p[1]);
                }
            } else if (t == link::LoraPktHead && l.master) {  // the first bytes of a long packet: LoraPkt follows
                const uint8_t n = g_parser.length();
                g_loraPktFirstLen = n <= sizeof(g_loraPktFirst) ? n : 0;
                if (g_loraPktFirstLen) memcpy(g_loraPktFirst, g_parser.payload(), g_loraPktFirstLen);
            } else if (t == link::LoraPkt && l.master) {  // one captured LoRa packet from the C5
                const uint8_t* p = g_parser.payload();
                if (g_parser.length() >= 4) {
                    c5::LoraPktInfo pk{};
                    pk.rssi = static_cast<int8_t>(p[0]);
                    pk.snr = static_cast<int8_t>(p[1]);
                    pk.crcOk = p[2];
                    pk.len = p[3];
                    const uint8_t* body = p + 4;
                    uint8_t avail = g_parser.length() - 4;
                    static uint8_t whole[255];
                    if (g_loraPktFirstLen && g_loraPktFirstLen + avail == pk.len) {  // a long packet: put it together
                        memcpy(whole, g_loraPktFirst, g_loraPktFirstLen);
                        memcpy(whole + g_loraPktFirstLen, body, avail);
                        body = whole;
                        avail = pk.len;
                    }
                    g_loraPktFirstLen = 0;
                    uint8_t keep = pk.len < avail ? pk.len : avail;
                    if (keep > sizeof(pk.data)) keep = sizeof(pk.data);
                    memcpy(pk.data, body, keep);
                    g_loraPkts[g_loraPktHead] = pk;
                    g_loraPktHead = (g_loraPktHead + 1) % 8;
                    if (g_loraPktN < 8) ++g_loraPktN;
                    ++g_loraPktCount;
                    g_loraPktMs = now;
                    if (g_loraSink != nullptr)  // the whole payload, for a consumer that records each packet
                        g_loraSink(pk, body, pk.len < avail ? pk.len : avail);
                    if (g_loraCapOpen) {  // log the full packet to the SD file
                        char line[560];
                        int k = snprintf(line, sizeof(line), "%d %d %u %u ", pk.rssi, pk.snr, pk.crcOk, pk.len);
                        for (uint8_t b = 0; b < avail && k + 3 < static_cast<int>(sizeof(line)); ++b)
                            k += snprintf(line + k, sizeof(line) - static_cast<size_t>(k), "%02X", body[b]);
                        if (k + 2 < static_cast<int>(sizeof(line))) { line[k++] = '\r'; line[k++] = '\n'; }
                        g_loraCapFile.write(reinterpret_cast<const uint8_t*>(line), static_cast<size_t>(k));
                        ++g_loraCapCount;
                        if ((g_loraCapCount & 0x0F) == 0) g_loraCapFile.flush();
                    }
                }
            } else if (t == link::EthHost && l.master) {  // one host from the C5's ARP sweep
                if (g_parser.length() >= 10) ethhosts::ingest(g_parser.payload(), g_parser.payload() + 4);
            } else if (t == link::EthJob && l.master) {  // a wired job on the C5 ended (the result says how)
                if (g_parser.length() >= 2) {
                    const uint8_t kind = g_parser.payload()[0], result = g_parser.payload()[1];
                    g_ethJobKind = kind;
                    g_ethJobResult = result;
                    g_ethJobSeq = g_ethJobSeq + 1;
                    if (result != link::EthJobOk && result != link::EthJobStopped) {
                        if (kind == link::EthJobLldp) neighbor::failed(ethernet::jobText(result));
                        else if (kind == link::EthJobArpWatch) arpguard::failed(ethernet::jobText(result));
                    }
                }
            } else if (t == link::EthHostEnd && l.master) {
                g_ethHostsDoneMs = now;
            } else if (t == link::EthPort && l.master) {  // one open port from the C5's port scan
                if (g_parser.length() >= 2) {
                    const uint8_t* p = g_parser.payload();
                    ethscan::ingestPort(static_cast<uint16_t>(p[0] | (p[1] << 8)));
                }
            } else if (t == link::EthScanEnd && l.master) {
                g_ethScanDoneMs = now;
            } else if (t == link::EthSvc && l.master) {  // one service from the C5's discovery
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 8) {  // ip[4] port(2) kind\0 name\0
                    char kind[16] = "", name[32] = "";
                    uint8_t k = 6, j = 0;
                    while (k < pn && p[k] != 0 && j < 15) kind[j++] = static_cast<char>(p[k++]);
                    kind[j] = '\0';
                    if (k < pn) ++k;  // skip the kind's '\0'
                    j = 0;
                    while (k < pn && p[k] != 0 && j < 31) name[j++] = static_cast<char>(p[k++]);
                    name[j] = '\0';
                    const uint16_t port = static_cast<uint16_t>(p[4] | (p[5] << 8));
                    services::ingest(name, kind, p, port);
                }
            } else if (t == link::EthSvcEnd && l.master) {
                g_servicesDoneMs = now;
            } else if (t == link::NbrSnap && l.master) {  // the C5's LLDP/CDP snapshot
                const uint8_t* p = g_parser.payload();
                if (g_parser.length() >= 5 + sizeof(lldp::Neighbour)) {
                    const uint32_t fs = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                                        (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
                    lldp::Neighbour n;
                    memcpy(&n, p + 5, sizeof(n));
                    neighbor::ingestSnapshot(fs, p[4] != 0, n);
                }
            } else if (t == link::ArpSnap && l.master) {  // the C5's arpwatch snapshot
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 5) {
                    const int bindings = p[0] | (p[1] << 8);
                    const int total = p[2] | (p[3] << 8);
                    int n = p[4];
                    if (n > 8) n = 8;
                    arpguard::Alert a[8];
                    uint8_t k = 5;
                    int got = 0;
                    for (int i = 0; i < n && k + 11 <= pn; ++i) {
                        memcpy(a[got].ip, p + k, 4);
                        k += 4;
                        memcpy(a[got].mac, p + k, 6);
                        k += 6;
                        a[got].kind = p[k++];
                        ++got;
                    }
                    arpguard::ingestSnapshot(bindings, total, a, got);
                }
            } else if (t == link::MitmSnap && l.master) {  // the C5's MITM snapshot
                const uint8_t* p = g_parser.payload();
                if (g_parser.length() >= 29) {
                    arpmitm::Stats s;
                    memcpy(&s.toGateway, p + 21, 4);
                    memcpy(&s.toHost, p + 25, 4);
                    arpmitm::ingestSnapshot(p[0] != 0, p + 1, p + 5, p + 11, p + 15, s);
                }
            } else if (t == link::Nrf24Snap && l.master) {  // the C5's 2.4 GHz scanner snapshot
                const uint8_t* p = g_parser.payload();
                if (g_parser.length() >= 5 + nrf24::kChannels) {
                    const uint32_t sw = static_cast<uint32_t>(p[1]) | (static_cast<uint32_t>(p[2]) << 8) |
                                        (static_cast<uint32_t>(p[3]) << 16) | (static_cast<uint32_t>(p[4]) << 24);
                    nrf24::ingestSnapshot(p[0] != 0, sw, p + 5);
                }
            } else if (t == link::MouseSnap && l.master) {  // the C5's Mousejack snapshot
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 3) {
                    int n = p[2];
                    if (n > mousejack::Registry::kMax) n = mousejack::Registry::kMax;
                    mousejack::Device devs[mousejack::Registry::kMax];
                    uint8_t k = 3;
                    int got = 0;
                    for (int i = 0; i < n && k + 9 <= pn; ++i) {
                        memcpy(devs[got].address, p + k, 5);
                        k += 5;
                        devs[got].channel = p[k++];
                        devs[got].packets = static_cast<uint16_t>(p[k] | (p[k + 1] << 8));
                        k += 2;
                        devs[got].maxLen = p[k++];
                        ++got;
                    }
                    mousejack::ingestSnapshot(p[0] != 0, p[1], devs, got);
                }
            } else if (t == link::MouseCapture && l.master) {  // one captured nRF24 packet -> SD
                if (g_nrfCapOpen && g_parser.length() >= 34) {
                    const uint8_t* d = g_parser.payload();  // [0]=channel [1]=len [2..33]=raw packet
                    const uint8_t* raw = d + 2;
                    char line[108];
                    int k = snprintf(line, sizeof(line), "%3u  %3u  %02X%02X%02X%02X%02X  ", d[0], d[1],
                                     raw[0], raw[1], raw[2], raw[3], raw[4]);
                    for (int i = 0; i < 32 && k + 3 < static_cast<int>(sizeof(line)); ++i)
                        k += snprintf(line + k, sizeof(line) - static_cast<size_t>(k), "%02X", raw[i]);
                    if (k + 2 < static_cast<int>(sizeof(line))) {
                        line[k++] = '\r';
                        line[k++] = '\n';
                    }
                    g_nrfCapFile.write(reinterpret_cast<const uint8_t*>(line), static_cast<size_t>(k));
                    ++g_nrfCapCount;
                    if ((g_nrfCapCount & 0x1F) == 0) g_nrfCapFile.flush();
                }
            } else if (t == link::RemoteCmd && !l.master) {
                static char line[160];  // the slave runs the command and streams its output back
                uint8_t n = g_parser.length() < 159 ? g_parser.length() : 159;
                memcpy(line, g_parser.payload(), n);
                line[n] = '\0';
                LinkOutput lo;
                console::commands().dispatch(line, lo);
                lo.flush();
                sendFrame(link::RemoteEnd);
            } else if (t == link::RemoteOut && l.master) {
                char tmp[64];  // the master prints the C5's output on its own console
                uint8_t n = g_parser.length() < 63 ? g_parser.length() : 63;
                memcpy(tmp, g_parser.payload(), n);
                tmp[n] = '\0';
                console::out().write(tmp);
            } else if (t == link::RemoteEnd && l.master) {
                console::out().write("\r\n");
            } else if (t == link::WifiNet && l.master) {
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 11) {  // bssid(6) ch rssi auth phy wps ssid...
                    char ssid[33];
                    uint8_t sl = static_cast<uint8_t>(pn - 11);
                    if (sl > 32) sl = 32;
                    memcpy(ssid, p + 11, sl);
                    ssid[sl] = '\0';
                    wifiscan::ingest(p, ssid, p[6], static_cast<int8_t>(p[7]), p[8], p[9], p[10] != 0);
                    ++g_wifiNets;
                }
            } else if (t == link::WifiEnd && l.master) {
                g_wifiDoneMs = now;
                g_c5Busy = false;
            } else if (t == link::StaInfo && l.master) {
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 15) {  // mac(6) rssi ch hasAp bssid(6) probe...
                    char probe[33];
                    uint8_t pl = static_cast<uint8_t>(pn - 15);
                    if (pl > 32) pl = 32;
                    memcpy(probe, p + 15, pl);
                    probe[pl] = '\0';
                    stations::ingest(p, static_cast<int8_t>(p[6]), p[7], p + 9, p[8] != 0, probe);
                }
            } else if (t == link::StaEnd && l.master) {
                g_staDoneMs = now;
                g_c5Busy = false;
            } else if (t == link::ProbeInfo && l.master) {
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 5) {  // reqs(2) devices rssi ch ssid...
                    char ssid[33];
                    uint8_t sl = static_cast<uint8_t>(pn - 5);
                    if (sl > 32) sl = 32;
                    memcpy(ssid, p + 5, sl);
                    ssid[sl] = '\0';
                    const uint32_t reqs = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8);
                    probes::ingest(ssid, reqs, p[2], static_cast<int8_t>(p[3]), p[4]);
                }
            } else if (t == link::ProbeEnd && l.master) {
                g_probeDoneMs = now;
                g_c5Busy = false;
            } else if (t == link::HiddenInfo && l.master) {
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 8) {  // bssid(6) ch revealed ssid...
                    char ssid[33];
                    uint8_t sl = static_cast<uint8_t>(pn - 8);
                    if (sl > 32) sl = 32;
                    memcpy(ssid, p + 8, sl);
                    ssid[sl] = '\0';
                    hidden::ingest(p, p[6], ssid, p[7] != 0);
                }
            } else if (t == link::HiddenEnd && l.master) {
                g_hiddenDoneMs = now;
                g_c5Busy = false;
            } else if (t == link::RssiSample && l.master) {
                if (g_parser.length() >= 2) {  // rssi(int8) heard(1/0): feed whichever screen is tracking
                    const int8_t r = static_cast<int8_t>(g_parser.payload()[0]);
                    const bool h = g_parser.payload()[1] != 0;
                    signal::ingest(r, h);
                    locate::ingest(r, h);
                }
            } else if (t == link::HoneypotInfo && l.master) {
                if (g_parser.length() >= 8) {  // mac[6] connects(1) online(1)
                    const uint8_t* p = g_parser.payload();
                    honeypot::ingest(p, p[6], p[7] != 0);
                }
            } else if (t == link::HoneypotEnd && l.master) {
                char s[16];  // the decoy's name
                uint8_t n = g_parser.length() < 15 ? g_parser.length() : 15;
                memcpy(s, g_parser.payload(), n);
                s[n] = '\0';
                honeypot::remoteSsid(s);
            } else if (t == link::CapturePcap && l.master) {
                if (g_capOpen) g_capFile.write(g_parser.payload(), g_parser.length());  // append to the PCAP
            } else if (t == link::CaptureEnd && l.master) {
                if (g_capOpen) {
                    g_capFile.flush();
                    g_capFile.close();
                    g_capOpen = false;
                }
            } else if (t == link::AttackStat && l.master) {
                if (g_parser.length() >= 4) {  // state(1) framesOrEapol(2) secsLeft(1)
                    const uint8_t* p = g_parser.payload();
                    const uint32_t v = static_cast<uint32_t>(p[1]) | (static_cast<uint32_t>(p[2]) << 8);
                    deauth::ingestStatus(static_cast<deauth::State>(p[0]), v, p[3]);
                }
            } else if (t == link::PwnPeer && l.master) {
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 17) {  // mac[6] ch rssi pwndTot(4) pwndRun(4) name\0 ver\0
                    uint32_t tot, run;
                    memcpy(&tot, p + 8, 4);
                    memcpy(&run, p + 12, 4);
                    char name[33] = "", ver[24] = "";
                    uint8_t k = 16;
                    uint8_t j = 0;
                    while (k < pn && p[k] != 0 && j < 32) name[j++] = static_cast<char>(p[k++]);
                    name[j] = '\0';
                    if (k < pn) ++k;  // skip the name's '\0'
                    j = 0;
                    while (k < pn && p[k] != 0 && j < 23) ver[j++] = static_cast<char>(p[k++]);
                    ver[j] = '\0';
                    pwnagotchi::ingest(p, name, ver, tot, run, p[6], static_cast<int8_t>(p[7]));
                }
            } else if (t == link::EapolRec && l.master) {
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 15) {  // ap[6] sta[6] ch keyVer flags essid...
                    char essid[33];
                    uint8_t sl = static_cast<uint8_t>(pn - 15);
                    if (sl > 32) sl = 32;
                    memcpy(essid, p + 15, sl);
                    essid[sl] = '\0';
                    const uint8_t fl = p[14];
                    eapol::ingestRecord(p, p + 6, essid, p[12], p[13], (fl & 4) != 0, (fl & 2) != 0, (fl & 1) != 0);
                }
            } else if (t == link::MonStats && l.master) {
                if (g_parser.length() >= 18) {  // 7 rates(2) channel(1) band(1) eapol(2)
                    const uint8_t* p = g_parser.payload();
                    monitor::Rates r;
                    r.total = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8);
                    r.mgmt = static_cast<uint32_t>(p[2]) | (static_cast<uint32_t>(p[3]) << 8);
                    r.ctrl = static_cast<uint32_t>(p[4]) | (static_cast<uint32_t>(p[5]) << 8);
                    r.data = static_cast<uint32_t>(p[6]) | (static_cast<uint32_t>(p[7]) << 8);
                    r.beacons = static_cast<uint32_t>(p[8]) | (static_cast<uint32_t>(p[9]) << 8);
                    r.probes = static_cast<uint32_t>(p[10]) | (static_cast<uint32_t>(p[11]) << 8);
                    r.deauths = static_cast<uint32_t>(p[12]) | (static_cast<uint32_t>(p[13]) << 8);
                    const uint32_t eap = static_cast<uint32_t>(p[16]) | (static_cast<uint32_t>(p[17]) << 8);
                    monitor::ingestStats(r, p[14], eap, p[15]);
                }
            } else if (t == link::MonChan && l.master) {
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 1) {
                    int n = p[0];
                    if (n > 40) n = 40;
                    uint8_t chs[40];
                    uint16_t rts[40];
                    int k = 1;
                    int got = 0;
                    for (int i = 0; i < n && k + 2 < pn; ++i) {
                        chs[got] = p[k];
                        rts[got] = static_cast<uint16_t>(p[k + 1] | (p[k + 2] << 8));
                        ++got;
                        k += 3;
                    }
                    monitor::ingestChannels(chs, rts, got);
                }
            } else if (t == link::MonAlertBegin && l.master) {
                monitor::ingestAlertsBegin();
            } else if (t == link::MonAlert && l.master) {
                const uint8_t* p = g_parser.payload();
                const uint8_t pn = g_parser.length();
                if (pn >= 16) {  // kind channel mac[6] mac2[6] count(2) ssid...
                    monitor::Alert a {};
                    a.kind = static_cast<monitor::AlertKind>(p[0]);
                    a.channel = p[1];
                    memcpy(a.mac, p + 2, 6);
                    memcpy(a.mac2, p + 8, 6);
                    a.count = static_cast<uint32_t>(p[14]) | (static_cast<uint32_t>(p[15]) << 8);
                    uint8_t sl = static_cast<uint8_t>(pn - 16);
                    if (sl > 32) sl = 32;
                    memcpy(a.ssid, p + 16, sl);
                    a.ssid[sl] = '\0';
                    a.at = now;
                    monitor::ingestAlert(a);
                }
            }
        }
    }
}

bool linkUp() { return g_lastRx != 0 && millis() - g_lastRx < 3000; }

void cmdLink(int argc, const char* const argv[], Output& out, void*) {
    const hal::LinkDef& l = hal::board().link;
    if (argc >= 2 && (argv[1][0] == 'i' || argv[1][0] == 'I')) {  // "link info"
        if (!l.master) {
            out.println("  only the master requests info");
            return;
        }
        const uint8_t cmd = kCmdGetInfo;
        sendFrame(link::Cmd, &cmd, 1);
        out.println("  info request sent to the C5; run 'link' to see the reply");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "sleep")) {  // test: put the C5 in deep sleep
        if (!l.master) { out.println("  only the master commands the C5"); return; }
        const uint8_t cmd = kCmdSleep;
        sendFrame(link::Cmd, &cmd, 1);
        if (g_port != nullptr) g_port->flush();
        out.println("  C5 -> deep sleep ('link wake' to bring it back, or it wakes at the next S3 boot)");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "wake")) {   // test: pulse the C5's EN to reboot it
        if (!l.master) { out.println("  only the master drives the EN line"); return; }
        if (l.resetPeer == hal::kNoPin) { out.println("  no EN wire (link.resetPeer is kNoPin)"); return; }
        pulsePeerReset();
        out.println("  pulsed the C5's EN: it reboots now");
        return;
    }
    out.printf("  role      %s\r\n", l.master ? "master (sends PING)" : "slave (replies PONG)");
    out.printf("  uart%u     tx=%d rx=%d @ %lu baud", static_cast<unsigned>(l.uart), l.tx, l.rx,
               static_cast<unsigned long>(g_baud));
    if (g_baud != l.baud) out.printf(" (fast, for a transfer; its own %lu)", static_cast<unsigned long>(l.baud));
    out.printf("\r\n");
    out.printf("  link      %s\r\n", linkUp() ? "UP" : "down (no peer yet)");
    out.printf("  dropped   %lu frame%s that did not check out\r\n", static_cast<unsigned long>(g_parser.bad()),
               g_parser.bad() == 1 ? "" : "s");
    if (g_pollCount > 0) {
        out.printf("  read      every %lu.%lu ms on average, %lu ms at the longest (since the last 'link')\r\n",
                   static_cast<unsigned long>(g_pollSum / g_pollCount),
                   static_cast<unsigned long>((g_pollSum * 10 / g_pollCount) % 10), static_cast<unsigned long>(g_pollMax));
        g_pollSum = g_pollCount = g_pollMax = 0;
    }
    out.printf("  ping      sent %lu, received %lu\r\n", static_cast<unsigned long>(g_pingSent),
               static_cast<unsigned long>(g_pingRecv));
    out.printf("  pong      received %lu\r\n", static_cast<unsigned long>(g_pongRecv));
    if (g_cmdRecv) out.printf("  cmd       handled %lu\r\n", static_cast<unsigned long>(g_cmdRecv));
    if (g_peerInfoMs) {
        out.printf("  peer      %s rev %u.%u, %u MHz, %u MB flash, heap %lu KB, up %lus (%lu ms ago)\r\n",
                   g_peerInfo.model, g_peerInfo.revision / 100, g_peerInfo.revision % 100, g_peerInfo.cpuMhz,
                   g_peerInfo.flashMB, static_cast<unsigned long>(g_peerInfo.heapFreeKB),
                   static_cast<unsigned long>(g_peerInfo.uptimeS),
                   static_cast<unsigned long>(millis() - g_peerInfoMs));
    }
    if (g_lastRx) {
        out.printf("  last rx   %lu ms ago\r\n", static_cast<unsigned long>(millis() - g_lastRx));
    }
}

// Run a console command on the C5 from the S3: 'c5 wifi scan' sends the line over the link, the C5
// runs it, and its output streams back and prints here. Master only. This is how the S3 drives the
// C5's radio tools until each screen gets wired to a typed command.
void cmdC5(int argc, const char* const argv[], Output& out, void*) {
    if (!hal::board().link.master) {
        out.println("  this board is not the link master");
        return;
    }
    if (argc < 2) {
        out.println("usage: c5 <command...>   (run a console command on the C5 over the link)");
        return;
    }
    char line[160];
    size_t p = 0;
    for (int i = 1; i < argc && p < sizeof(line) - 1; ++i) {
        if (i > 1 && p < sizeof(line) - 1) line[p++] = ' ';
        for (const char* s = argv[i]; *s != '\0' && p < sizeof(line) - 1; ++s) line[p++] = *s;
    }
    line[p] = '\0';
    sendFrame(link::RemoteCmd, reinterpret_cast<const uint8_t*>(line), static_cast<uint8_t>(p));
    out.printf("  -> C5: %s\r\n", line);
}

// Fill the S3's Wi-Fi table from the C5's radio: clears the table, asks the C5 to scan, and the
// networks stream back into wifiscan (see the WifiNet handler). Then 'wifi' shows the C5's networks,
// 5 GHz included. Master only. This is the first screen-level tool migrated onto the link.
// Mark a C5 scan/list request as in flight, so the screens can show a spinner and disable their
// action buttons until the result streams in. Cleared by the matching End frame, or the deadline.
void markC5Busy() {
    g_c5Busy = true;
    g_c5BusyUntil = millis() + 20000;  // safety: never leave the spinner stuck if an End is missed
}

void requestWifiInternal() {
    wifiscan::clear();
    g_wifiNets = 0;
    markC5Busy();
    const uint8_t cmd = kCmdWifiList;
    sendFrame(link::Cmd, &cmd, 1);
}

void requestStationsInternal() {
    stations::clear();
    markC5Busy();
    const uint8_t cmd = kCmdStations;
    sendFrame(link::Cmd, &cmd, 1);
}

void requestProbesInternal() {
    probes::clear();
    markC5Busy();
    const uint8_t cmd = kCmdProbes;
    sendFrame(link::Cmd, &cmd, 1);
}

void requestHiddenInternal() {
    hidden::clear();
    markC5Busy();
    const uint8_t cmd = kCmdHidden;
    sendFrame(link::Cmd, &cmd, 1);
}

void trackStartInternal(const uint8_t* bssid, uint8_t channel) {
    uint8_t p[8];
    p[0] = kCmdTrackStart;
    memcpy(p + 1, bssid, 6);
    p[7] = channel;
    sendFrame(link::Cmd, p, sizeof(p));
}

void trackStopInternal() {
    const uint8_t cmd = kCmdTrackStop;
    sendFrame(link::Cmd, &cmd, 1);
}

void honeypotStartInternal() {
    const uint8_t cmd = kCmdHoneypotStart;
    sendFrame(link::Cmd, &cmd, 1);
}

void honeypotStopInternal() {
    const uint8_t cmd = kCmdHoneypotStop;
    sendFrame(link::Cmd, &cmd, 1);
}

void deauthKickInternal(const uint8_t* bssid, uint8_t channel, const uint8_t* client, uint32_t seconds) {
    uint8_t p[16];
    p[0] = kCmdDeauth;
    memcpy(p + 1, bssid, 6);
    p[7] = channel;
    p[8] = seconds > 255 ? 255 : static_cast<uint8_t>(seconds);
    p[9] = client ? 1 : 0;
    if (client) memcpy(p + 10, client, 6);
    else memset(p + 10, 0, 6);
    sendFrame(link::Cmd, p, sizeof(p));
}

void handshakeInternal(const uint8_t* bssid, uint8_t channel, uint32_t kick) {
    openCaptureFile();  // the C5 streams the handshake PCAP here; even if it fails, the C5 still kicks
    uint8_t p[9];
    p[0] = kCmdHandshake;
    memcpy(p + 1, bssid, 6);
    p[7] = channel;
    p[8] = kick > 255 ? 255 : static_cast<uint8_t>(kick);
    sendFrame(link::Cmd, p, sizeof(p));
}

void attackStopInternal() {
    const uint8_t cmd = kCmdAttackStop;
    sendFrame(link::Cmd, &cmd, 1);
}

void pwnagotchiStartInternal(uint8_t channel) {
    const uint8_t p[2] = {kCmdPwnStart, channel};
    sendFrame(link::Cmd, p, sizeof(p));
}

void pwnagotchiStopInternal() {
    const uint8_t cmd = kCmdPwnStop;
    sendFrame(link::Cmd, &cmd, 1);
}

void eapolStartInternal(uint8_t channel) {
    const uint8_t p[2] = {kCmdEapolStart, channel};
    sendFrame(link::Cmd, p, sizeof(p));
}

void eapolStopInternal() {
    const uint8_t cmd = kCmdEapolStop;
    sendFrame(link::Cmd, &cmd, 1);
}

bool eapolSaveInternal(char* path, size_t size) {
    if (!openStreamFile("handshakes", "hc22000")) return false;  // the C5 streams the hc22000 here
    const uint8_t cmd = kCmdEapolSave;
    sendFrame(link::Cmd, &cmd, 1);
    if (path != nullptr && size > 0) {
        strncpy(path, g_capPath, size - 1);
        path[size - 1] = '\0';
    }
    return true;
}

void monitorStartInternal(uint8_t band) {
    const uint8_t p[2] = {kCmdMonStart, band};
    sendFrame(link::Cmd, p, sizeof(p));
}

void monitorStopInternal() {
    const uint8_t cmd = kCmdMonStop;
    sendFrame(link::Cmd, &cmd, 1);
}

void monitorClearAlertsInternal() {
    const uint8_t cmd = kCmdMonClearAlerts;
    sendFrame(link::Cmd, &cmd, 1);  // the C5 drops its list; its next stream refreshes ours to empty
    monitor::clearAlerts();         // clear the local mirror now, so the screen updates at once
}

void restartC5Internal() {
    if (hal::board().link.resetPeer != hal::kNoPin) {
        pulsePeerReset();  // hardware reset via EN: robust, and the C5 reboots first
        return;
    }
    const uint8_t cmd = kCmdRestart;  // no EN wire: ask over the link instead
    sendFrame(link::Cmd, &cmd, 1);
    if (g_port != nullptr) g_port->flush();  // the byte must be on the wire before the master reboots
}

void sleepPeerInternal() {
    const uint8_t cmd = kCmdSleep;
    sendFrame(link::Cmd, &cmd, 1);
    if (g_port != nullptr) g_port->flush();  // the C5 must get the byte before it (and the master) sleeps
}

void cmdC5Wifi(int, const char* const[], Output& out, void*) {
    if (!hal::board().link.master) {
        out.println("  this board is not the link master");
        return;
    }
    requestWifiInternal();
    out.println("  asked the C5 to scan; in ~15 s run 'wifi' to see its networks");
}

// Capture Wi-Fi frames on the C5 and write the PCAP to this board's SD card: the C5 captures (any
// channel the C5 sees, 2.4 or 5 GHz) and streams the bytes over the link; here we append them to the
// file. 'c5cap [channel]' captures all traffic; 'c5cap eapol [channel]' keeps only the WPA handshake
// (tiny - the right mode for a 5 GHz handshake over the link); 'c5cap stop' ends. Master only.
void cmdC5Cap(int argc, const char* const argv[], Output& out, void*) {
    if (!hal::board().link.master) {
        out.println("  this board is not the link master");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "stop")) {
        const uint8_t cmd = kCmdCaptureStop;
        sendFrame(link::Cmd, &cmd, 1);  // the C5 flushes and sends CaptureEnd; we close the file then
        out.println("  stopping: the C5 flushes the last frames, then the file closes");
        return;
    }
    if (!openCaptureFile()) {
        out.println("  no SD card to write the capture to");
        return;
    }
    bool eapol = false;
    int chArg = 1;
    if (argc >= 2 && equalsIgnoreCase(argv[1], "eapol")) {
        eapol = true;
        chArg = 2;
    }
    const uint8_t ch = argc > chArg ? static_cast<uint8_t>(atoi(argv[chArg])) : 0;
    const uint8_t p[3] = {kCmdCaptureStart, ch, static_cast<uint8_t>(eapol ? 1 : 0)};
    sendFrame(link::Cmd, p, sizeof(p));
    out.printf("  capturing on the C5%s%s -> %s ('c5cap stop' to end)\r\n", ch ? "" : " (hopping)",
               eapol ? " [handshake/EAPOL only]" : "", g_capPath);
}

// Track one AP's signal on the C5 and feed it into Signal/Locate on this board, the same path the
// Signal and Locate screens use. 'c5track <bssid> <ch>' starts it, 'c5track stop' ends it; 'signal'
// then shows the samples streaming in. Master only.
void cmdC5Track(int argc, const char* const argv[], Output& out, void*) {
    if (!hal::board().link.master) {
        out.println("  this board is not the link master");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "stop")) {
        trackStopInternal();
        signal::stop();
        out.println("  tracking stopped");
        return;
    }
    if (argc < 3) {
        out.println("usage: c5track <bssid> <channel>   |   c5track stop");
        return;
    }
    unsigned b[6];
    if (sscanf(argv[1], "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) {
        out.println("  give a BSSID, like AA:BB:CC:DD:EE:FF");
        return;
    }
    uint8_t bssid[6];
    for (int i = 0; i < 6; ++i) bssid[i] = static_cast<uint8_t>(b[i]);
    const uint8_t ch = static_cast<uint8_t>(atoi(argv[2]));
    signal::startRemote(bssid, ch, "");
    trackStartInternal(bssid, ch);
    out.printf("  tracking %s on ch %u via the C5; run 'signal' to see the samples\r\n", argv[1], ch);
}

class LinkTool : public Tool {
public:
    const char* id() const override { return "link"; }
    const char* title() const override { return "C5 link"; }
    ToolCategory category() const override { return ToolCategory::System; }
    uint32_t requiredCaps() const override { return hal::CapLink; }

    void begin(CommandTable& commands) override {
        linkBegin();
        commands.add({"link", "[info|sleep|wake]",
                       "S3<->C5 link: status; 'link info' asks the C5; 'link sleep'/'wake' power the C5", cmdLink,
                      this});
        commands.add({"c5", "<command...>", "Run a console command on the C5 over the link", cmdC5, this});
        commands.add({"c5wifi", "", "Scan Wi-Fi on the C5 and fill this board's table", cmdC5Wifi, this});
        commands.add({"c5track", "<bssid> <ch> | stop", "Track an AP's signal on the C5 (Signal/Locate)", cmdC5Track,
                      this});
        commands.add({"c5cap", "[channel] | stop", "Capture on the C5, write the PCAP to this board's SD", cmdC5Cap,
                      this});
    }
    void loop() override { linkPoll(); }
};

}  // namespace

namespace linkota {

void send(const uint8_t* payload, uint8_t len) { sendFrame(link::Ota, payload, len); }
void setHandler(Handler handler) { g_otaHandler = handler; }

void setBaud(uint32_t baud) {
    if (g_port == nullptr || baud == 0) return;
    if (g_txMutex) xSemaphoreTake(g_txMutex, portMAX_DELAY);  // no frame half sent at one speed, half at the other
    g_port->flush();  // what was sent goes out at the old speed first
    g_port->updateBaudRate(baud);
    g_baud = baud;
    if (g_txMutex) xSemaphoreGive(g_txMutex);
    MLOGI("link", "speed %lu baud", static_cast<unsigned long>(baud));
}
uint32_t baud() { return g_baud; }
uint32_t ownBaud() { return hal::board().link.baud; }
uint32_t droppedFrames() { return g_parser.bad(); }

}  // namespace linkota

namespace c5 {

bool available() { return hal::has(hal::CapLink) && hal::board().link.master; }
bool linkUp() { return ::mantis::linkUp(); }  // the anonymous-namespace helper above
void requestWifi() { requestWifiInternal(); }
void requestStations() { requestStationsInternal(); }
void requestProbes() { requestProbesInternal(); }
void requestHidden() { requestHiddenInternal(); }
void trackStart(const uint8_t* bssid, uint8_t channel) { trackStartInternal(bssid, channel); }
void trackStop() { trackStopInternal(); }
void honeypotStart() { honeypotStartInternal(); }
void honeypotStop() { honeypotStopInternal(); }
void deauthKick(const uint8_t* bssid, uint8_t channel, const uint8_t* client, uint32_t seconds) {
    deauthKickInternal(bssid, channel, client, seconds);
}
void handshake(const uint8_t* bssid, uint8_t channel, uint32_t kickSeconds) {
    handshakeInternal(bssid, channel, kickSeconds);
}
void attackStop() { attackStopInternal(); }
const char* captureFile() { return g_capPath; }
void pwnagotchiStart(uint8_t channel) { pwnagotchiStartInternal(channel); }
void pwnagotchiStop() { pwnagotchiStopInternal(); }
void eapolStart(uint8_t channel) { eapolStartInternal(channel); }
void eapolStop() { eapolStopInternal(); }
bool eapolSave(char* path, size_t size) { return eapolSaveInternal(path, size); }
void monitorStart(uint8_t band) { monitorStartInternal(band); }
void monitorStop() { monitorStopInternal(); }
void monitorClearAlerts() { monitorClearAlertsInternal(); }
void restart() { restartC5Internal(); }
void sleep() { sleepPeerInternal(); }
void wake() { pulsePeerReset(); }

bool captureStart() {  // start a capture on the C5 (alongside a running Monitor), stream it to our SD
    if (!openCaptureFile()) return false;
    // channel 0 = keep the Monitor's band; EAPOL-only: a full capture of a busy band would flood the
    // 115200-baud link and starve the Monitor's own figures (and the CaptureEnd that ends it). The
    // handshake frames are rare and tiny, so the link stays clear and the Monitor keeps updating.
    const uint8_t p[3] = {kCmdCaptureStart, 0, 1};
    sendFrame(link::Cmd, p, sizeof(p));
    return true;
}
void captureStop() {
    const uint8_t cmd = kCmdCaptureStop;
    sendFrame(link::Cmd, &cmd, 1);
    if (g_capOpen) {  // close here too, so the button recovers even if the C5's CaptureEnd is missed
        g_capFile.flush();
        g_capFile.close();
        g_capOpen = false;
    }
}
bool capturing() { return g_capOpen; }
uint32_t wifiCount() { return g_wifiNets; }
uint32_t wifiDoneMs() { return g_wifiDoneMs; }
bool scanning() { return g_c5Busy && static_cast<int32_t>(millis() - g_c5BusyUntil) < 0; }

void requestInfo() {
    const uint8_t cmd = kCmdGetInfo;
    sendFrame(link::Cmd, &cmd, 1);
}
const link::PeerInfo& peerInfo() { return g_peerInfo; }
bool peerInfoValid() { return g_peerInfoMs != 0; }
uint32_t peerInfoAgeMs() { return g_peerInfoMs == 0 ? 0 : (millis() - g_peerInfoMs); }

void requestDiag() { const uint8_t c = kCmdGetDiag; sendFrame(link::Cmd, &c, 1); }
const link::DiagReport& diag() { return g_diag; }
bool diagValid() { return g_diagMs != 0; }
uint32_t diagAgeMs() { return g_diagMs == 0 ? 0 : (millis() - g_diagMs); }

void ethUp() { const uint8_t c = kCmdEthUp; sendFrame(link::Cmd, &c, 1); }
void ethDown() { const uint8_t c = kCmdEthDown; sendFrame(link::Cmd, &c, 1); }
void ethRefresh() { const uint8_t c = kCmdEthStatus; sendFrame(link::Cmd, &c, 1); }
const link::EthStatus& ethStatus() { return g_ethStatus; }
uint32_t ethStatusMs() { return g_ethStatusMs; }
uint32_t ethJobSeq() { return g_ethJobSeq; }
uint8_t ethJobKind() { return g_ethJobKind; }
uint8_t ethJobResult() { return g_ethJobResult; }
bool waitEthJob(uint8_t kind, uint32_t seq, uint32_t timeoutMs) {
    const uint32_t t0 = millis();
    while (millis() - t0 < timeoutMs) {
        if (g_ethJobSeq != seq && g_ethJobKind == kind) return true;
        delay(50);
    }
    return false;
}

void subghzSetFreq(uint32_t hz) {
    const uint8_t p[5] = {kCmdSubghzFreq, static_cast<uint8_t>(hz), static_cast<uint8_t>(hz >> 8),
                          static_cast<uint8_t>(hz >> 16), static_cast<uint8_t>(hz >> 24)};
    sendFrame(link::Cmd, p, sizeof(p));
}
void subghzRssi() { const uint8_t c = kCmdSubghzRssi; sendFrame(link::Cmd, &c, 1); }
void subghzLearn(uint32_t ms) {
    const uint8_t p[5] = {kCmdSubghzLearn, static_cast<uint8_t>(ms), static_cast<uint8_t>(ms >> 8),
                          static_cast<uint8_t>(ms >> 16), static_cast<uint8_t>(ms >> 24)};
    sendFrame(link::Cmd, p, sizeof(p));
}
void subghzReplay() { const uint8_t c = kCmdSubghzReplay; sendFrame(link::Cmd, &c, 1); }
void subghzRequest() { const uint8_t c = kCmdSubghzStatus; sendFrame(link::Cmd, &c, 1); }
const link::SubghzStatus& subghzStatus() { return g_subghzStatus; }
uint32_t subghzStatusMs() { return g_subghzStatusMs; }

void loraStart(uint32_t hz, uint8_t sf, uint8_t bw, uint8_t sync, uint8_t preamble, uint8_t cr, uint8_t ldro,
               uint8_t sweep) {
    g_loraPktN = 0;
    g_loraPktHead = 0;
    g_loraPktCount = 0;
    g_loraPktFirstLen = 0;
    const uint8_t p[12] = {kCmdLoraStart, static_cast<uint8_t>(hz), static_cast<uint8_t>(hz >> 8),
                           static_cast<uint8_t>(hz >> 16), static_cast<uint8_t>(hz >> 24), sf, bw, sync, preamble,
                           cr, ldro, sweep};
    sendFrame(link::Cmd, p, sizeof(p));
}
void loraStop() { const uint8_t c = kCmdLoraStop; sendFrame(link::Cmd, &c, 1); }
const link::LoraStatus& loraStatus() { return g_loraStatus; }
uint32_t loraStatusMs() { return g_loraStatusMs; }

bool loraLogStart(const char* path) { return openLoraCaptureFile(path); }
void setLoraPacketSink(LoraPacketSink sink) { g_loraSink = sink; }
void loraBandStart(uint32_t firstHz, uint32_t stepHz, uint8_t n, uint8_t bw, uint16_t rowMs) {
    g_loraPktN = 0;
    g_loraPktHead = 0;
    g_loraPktCount = 0;
    const uint8_t p[13] = {kCmdLoraBand,
                           static_cast<uint8_t>(firstHz), static_cast<uint8_t>(firstHz >> 8),
                           static_cast<uint8_t>(firstHz >> 16), static_cast<uint8_t>(firstHz >> 24),
                           static_cast<uint8_t>(stepHz), static_cast<uint8_t>(stepHz >> 8),
                           static_cast<uint8_t>(stepHz >> 16), static_cast<uint8_t>(stepHz >> 24),
                           n, bw, static_cast<uint8_t>(rowMs), static_cast<uint8_t>(rowMs >> 8)};
    sendFrame(link::Cmd, p, sizeof(p));
}
void setLoraBandSink(LoraBandSink sink) { g_bandSink = sink; }
uint32_t loraBandSeq() { return g_loraBandSeq; }
void loraTx(const uint8_t* data, uint8_t len, int8_t dbm) {
    const uint8_t head = len > kLoraTxRoom ? static_cast<uint8_t>(len - kLoraTxRoom) : 0;
    uint8_t p[2 + kLoraTxRoom];
    if (head) {  // a long packet: its first bytes ahead, the C5 puts them back in front
        p[0] = kCmdLoraTxHead;
        memcpy(p + 1, data, head);
        sendFrame(link::Cmd, p, static_cast<uint8_t>(1 + head));
    }
    p[0] = kCmdLoraTx;
    p[1] = static_cast<uint8_t>(dbm);
    memcpy(p + 2, data + head, len - head);
    sendFrame(link::Cmd, p, static_cast<uint8_t>(2 + len - head));
}
uint32_t loraTxSeq() { return g_loraTxSeq; }
const LoraTxInfo& loraTxInfo() { return g_loraTx; }
void loraLogStop() {
    if (g_loraCapOpen) {
        g_loraCapFile.flush();
        g_loraCapFile.close();
        g_loraCapOpen = false;
    }
}
bool loraLogging() { return g_loraCapOpen; }
uint32_t loraLogCount() { return g_loraCapCount; }
const char* loraLogFile() { return g_loraCapPath; }
uint32_t loraPktCount() { return g_loraPktCount; }
uint32_t loraPktMs() { return g_loraPktMs; }
int loraRecentCount() { return g_loraPktN; }
const LoraPktInfo& loraRecent(int i) {
    if (i < 0) i = 0;
    if (i >= g_loraPktN) i = g_loraPktN > 0 ? g_loraPktN - 1 : 0;
    const int idx = (g_loraPktHead - 1 - i + 16) % 8;  // i = 0 is the newest
    return g_loraPkts[idx];
}
void requestSubghzScan() { const uint8_t c = kCmdSubghzScan; sendFrame(link::Cmd, &c, 1); }
const SubghzScanResult& subghzScan() { return g_subghzScan; }
uint32_t subghzScanMs() { return g_subghzScanMs; }

void requestSubghzCap() {
    g_subghzCapN = 0;
    const uint8_t c = kCmdSubghzGetCap;
    sendFrame(link::Cmd, &c, 1);
}
const uint16_t* subghzCapBuf() { return g_subghzCapBuf.data(); }
int subghzCapN() { return g_subghzCapN; }
uint32_t subghzCapMs() { return g_subghzCapMs; }
void sendSubghzCap(const uint16_t* edges, int n) {
    for (int sent = 0; sent < n;) {
        int chunk = n - sent;
        if (chunk > 120) chunk = 120;
        uint8_t p[3 + 120 * 2];
        p[0] = kCmdSubghzPutCap;
        p[1] = static_cast<uint8_t>(sent & 0xFF);
        p[2] = static_cast<uint8_t>((sent >> 8) & 0xFF);
        for (int i = 0; i < chunk; ++i) {
            p[3 + i * 2] = static_cast<uint8_t>(edges[sent + i] & 0xFF);
            p[3 + i * 2 + 1] = static_cast<uint8_t>((edges[sent + i] >> 8) & 0xFF);
        }
        sendFrame(link::Cmd, p, static_cast<uint8_t>(3 + chunk * 2));
        sent += chunk;
    }
}

void requestEthHosts() {
    ethhosts::clear();  // start fresh; the C5 streams the hosts it finds into our table
    const uint8_t c = kCmdEthHosts;
    sendFrame(link::Cmd, &c, 1);
}
uint32_t ethHostsDoneMs() { return g_ethHostsDoneMs; }

void requestEthScan(const uint8_t ip[4]) {
    ethscan::clearPorts();
    uint8_t p[5];
    p[0] = kCmdEthScan;
    memcpy(p + 1, ip, 4);
    sendFrame(link::Cmd, p, sizeof(p));
}
uint32_t ethScanDoneMs() { return g_ethScanDoneMs; }

void requestServices() {
    services::clear();
    const uint8_t c = kCmdServices;
    sendFrame(link::Cmd, &c, 1);
}
uint32_t servicesDoneMs() { return g_servicesDoneMs; }

void neighborStart() { const uint8_t c = kCmdNbrStart; sendFrame(link::Cmd, &c, 1); }
void neighborStop() { const uint8_t c = kCmdNbrStop; sendFrame(link::Cmd, &c, 1); }
void arpwatchStart() { const uint8_t c = kCmdArpStart; sendFrame(link::Cmd, &c, 1); }
void arpwatchStop() { const uint8_t c = kCmdArpStop; sendFrame(link::Cmd, &c, 1); }
void arpwatchClear() { const uint8_t c = kCmdArpClear; sendFrame(link::Cmd, &c, 1); }
void mitmStart(const uint8_t ip[4]) {
    uint8_t p[5];
    p[0] = kCmdMitmStart;
    memcpy(p + 1, ip, 4);
    sendFrame(link::Cmd, p, sizeof(p));
}
void mitmStop() { const uint8_t c = kCmdMitmStop; sendFrame(link::Cmd, &c, 1); }
void nrf24Start() { const uint8_t c = kCmdNrf24Start; sendFrame(link::Cmd, &c, 1); }
void nrf24Stop() { const uint8_t c = kCmdNrf24Stop; sendFrame(link::Cmd, &c, 1); }
void mousejackStart() { const uint8_t c = kCmdMouseStart; sendFrame(link::Cmd, &c, 1); }
void mousejackInject(const uint8_t addr[5], uint8_t channel, const char* text) {
    uint8_t p[55];
    p[0] = kCmdMouseInject;
    memcpy(p + 1, addr, 5);
    p[6] = channel;
    int n = 0;
    for (const char* q = text; *q != '\0' && n < 48; ++q) p[7 + n++] = static_cast<uint8_t>(*q);
    sendFrame(link::Cmd, p, static_cast<size_t>(7 + n));
}
void mousejackStop() { const uint8_t c = kCmdMouseStop; sendFrame(link::Cmd, &c, 1); }
bool mousejackCaptureStart() {
    if (!openNrfCaptureFile()) return false;  // open the SD file in /mantis/nrf24 first
    const uint8_t c = kCmdMouseCapStart;
    sendFrame(link::Cmd, &c, 1);
    return true;
}
void mousejackCaptureStop() {
    const uint8_t c = kCmdMouseCapStop;
    sendFrame(link::Cmd, &c, 1);
    if (g_nrfCapOpen) {
        g_nrfCapFile.flush();
        g_nrfCapFile.close();
        g_nrfCapOpen = false;
    }
}
bool mousejackCapturing() { return g_nrfCapOpen; }
const char* mousejackCaptureFile() { return g_nrfCapPath; }
uint32_t mousejackCaptureCount() { return g_nrfCapCount; }
uint32_t pingSent() { return g_pingSent; }
uint32_t pongRecv() { return g_pongRecv; }
uint32_t lastRxAgeMs() { return g_lastRx == 0 ? 0 : (millis() - g_lastRx); }
bool everHeard() { return g_lastRx != 0; }

}  // namespace c5

}  // namespace mantis

using mantis::LinkTool;
MANTIS_TOOL(LinkTool)
