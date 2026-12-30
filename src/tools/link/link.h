// Mantis - public API of the inter-board link, for the UI to drive the C5.
//
// The link tool itself (link.cpp) runs the UART, the PING/PONG and the command channel. These few
// functions let a screen on the S3 ask the C5 to do radio work and read the result out of the local
// tool tables (e.g. wifiscan), so the existing screens render the C5's data unchanged.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "mantis_link.h"  // link::PeerInfo

namespace mantis::linkota {

// The update over the air's frames (link type Ota, see mantis_otalink.h), on both boards. send() puts one
// on the link to the other board (safe from any task); the handler gets every one that arrives, from the
// task that runs the link (the main loop) - it must not block.
using Handler = void (*)(const uint8_t* payload, uint8_t len);
void send(const uint8_t* payload, uint8_t len);
void setHandler(Handler handler);

// The link's speed. The update raises it for a transfer, both boards together (otalink Speed), and puts it
// back to the board's own after; what was already sent leaves at the old speed first. Safe from any task.
void setBaud(uint32_t baud);
uint32_t baud();
uint32_t ownBaud();
// Frames this board received that did not check out, since the start (the link's error count).
uint32_t droppedFrames();

}  // namespace mantis::linkota

namespace mantis::c5 {

// True when this board is the link master and the C5 is wired (CapLink): the screens should source
// their radio data from the C5 instead of the local radio.
bool available();

// True when the C5 is answering on the link (a valid frame arrived in the last few seconds). False
// when this board is not the master or the C5 has gone silent. For the status-bar link indicator.
bool linkUp();

// Ask the C5 to scan Wi-Fi and stream the networks into the local wifiscan table. Clears the table
// first; the networks arrive over the next ~15 s (see the WifiNet handler in link.cpp).
void requestWifi();

// Ask the C5 to track Wi-Fi stations (client devices) and stream them into the local stations table.
void requestStations();

// Ask the C5 to log probe requests and stream the probed names into the local probes table.
void requestProbes();

// Ask the C5 to look for hidden networks and stream them into the local hidden table.
void requestHidden();

// Ask the C5 to lock on one access point's channel and stream its RSSI (for Signal and Locate). The
// samples arrive as RssiSample frames and are fed to signal::ingest()/locate::ingest(). trackStop()
// ends it and frees the C5's radio.
void trackStart(const uint8_t* bssid, uint8_t channel);
void trackStop();

// Ask the C5 to run the honeypot decoy AP and stream the devices that connect to it into the local
// honeypot table (see the HoneypotInfo handler in link.cpp). honeypotStop() takes the decoy down.
void honeypotStart();
void honeypotStop();

// Deauth/handshake on the C5 (its radio reaches targets the S3 cannot hear, 5 GHz included).
// deauthKick transmits a targeted deauth; handshake kicks then captures the WPA handshake (EAPOL),
// which the C5 streams to this board's SD (captureFile() is the path). attackStop ends either.
void deauthKick(const uint8_t* bssid, uint8_t channel, const uint8_t* client, uint32_t seconds);
void handshake(const uint8_t* bssid, uint8_t channel, uint32_t kickSeconds);
void attackStop();
const char* captureFile();

// Ask the C5 to listen for Pwnagotchi units (channel 0 = hop) and stream the ones it hears into the
// local pwnagotchi table (see the PwnPeer handler in link.cpp). pwnagotchiStop() ends it.
void pwnagotchiStart(uint8_t channel);
void pwnagotchiStop();

// Ask the C5 to sniff WPA handshakes/PMKIDs (channel 0 = hop) and stream the record summaries into
// the local eapol table. eapolSave() asks the C5 to generate the hc22000 and streams it to this
// board's SD (path is written back). eapolStop() ends the sniffer.
void eapolStart(uint8_t channel);
void eapolStop();
bool eapolSave(char* path, size_t size);

// Ask the C5 to run the packet Monitor on a band (1 = 2.4 GHz, 2 = 5 GHz) and stream its figures
// (rates, per-channel rates, attack alerts) into the local monitor state. monitorStop() ends it.
void monitorStart(uint8_t band);
void monitorStop();

// Tell the C5 to drop its attack-alert list (the Threats screen's Clear button) and clear the local
// mirror now, so the screen empties at once and the C5 does not re-stream the old alerts.
void monitorClearAlerts();

// Tell the C5 (slave) to restart. Used by the dual-board Restart: the master sends this (or pulses
// the C5's EN line when wired), waits a moment so the C5 reboots first, then restarts itself.
void restart();

// Power off / wake the C5 (slave). sleep() tells the C5 to deep-sleep (the Power screen's power-off).
// wake() pulses the C5's EN line (link.resetPeer) to reboot it - the only way back from deep sleep,
// where the link is dead. The master also pulses EN by itself at boot if the C5 stays silent (a
// power-off wake). Both are no-ops on a board that is not the link master.
void sleep();
void wake();

// Start/stop a PCAP capture on the C5 (alongside the running Monitor), streamed to this board's SD.
bool captureStart();
void captureStop();
bool capturing();  // a capture file is open on this board

// Networks received from the C5 since the last requestWifi(), and when its list last completed.
uint32_t wifiCount();
uint32_t wifiDoneMs();

// True while a C5 scan/list request (Wi-Fi, stations, probes, hidden) is in flight: the screens show
// a spinner and disable their scan/action buttons until the result streams in (or a 20 s safety
// deadline passes). Lets the field user tell "working" from "stuck".
bool scanning();

// The C5's hardware summary (model, chip, memory, firmware, uptime), as it last answered a "get info".
// requestInfo() asks the C5 for a fresh one; peerInfoValid() is false until the first reply arrives;
// peerInfoAgeMs() is how long ago it came. For the System screen's C5 panel.
void requestInfo();
const link::PeerInfo& peerInfo();
bool peerInfoValid();
uint32_t peerInfoAgeMs();

// Ask the C5 for a module self-check (the Diagnostics screen's C5 tab). requestDiag() sends the
// command; the C5 replies with a DiagReport (its modules, each up or down), cached here. diagValid()
// is false until the first reply arrives; diagAgeMs() is how long ago it came.
void requestDiag();
const link::DiagReport& diag();
bool diagValid();
uint32_t diagAgeMs();

// Drive the C5's wired Ethernet (W5500) over the link, for the Ethernet screen on the S3: the W5500
// is on the C5, so the screen asks the C5 to bring the link up/down or refresh it. ethUp/ethDown/
// ethRefresh send the command; the C5 runs it and replies with its state, cached here. ethStatus()
// is the last state received; ethStatusMs() is when it arrived (0 = never) - the proxy in the
// ethernet tool waits on it to change after sending a command.
void ethUp();
void ethDown();
void ethRefresh();
const link::EthStatus& ethStatus();
uint32_t ethStatusMs();

// Every wired job on the C5 (up, hosts, port scan, services, LLDP, ARP watch) ends with an EthJob frame:
// its kind and result (link::EthJobKind, link::EthJobResult). ethJobSeq() counts them: a proxy reads it
// before sending, then waitEthJob() waits, on the worker task, for the job of that kind to end.
uint32_t ethJobSeq();
uint8_t ethJobKind();
uint8_t ethJobResult();
bool waitEthJob(uint8_t kind, uint32_t seq, uint32_t timeoutMs);

// Ask the C5 to ARP-sweep the wired subnet and stream the hosts into the local ethhosts table (the
// Hosts screen renders them). requestEthHosts() clears the table and sends the command; the C5 runs
// the sweep (a few seconds) then streams EthHost frames and an EthHostEnd. ethHostsDoneMs() is when
// the sweep last finished (0 = never) - the proxy in the ethhosts tool waits on it to change.
void requestEthHosts();
uint32_t ethHostsDoneMs();

// Ask the C5 to port-scan a wired host (ethscan) or discover services on the wire (services) and
// stream the results into the local tables the screens render. Same model as requestEthHosts.
void requestEthScan(const uint8_t ip[4]);
uint32_t ethScanDoneMs();
void requestServices();
uint32_t servicesDoneMs();

// Continuous wired monitors that run on the C5 and stream a snapshot ~1x a second into the local
// tool (the screens render it unchanged). start/stop forward the command; the ingest happens in the
// link's poll. arpwatch also has clear(); mitm takes the victim IP.
void neighborStart();
void neighborStop();
void arpwatchStart();
void arpwatchStop();
void arpwatchClear();
void mitmStart(const uint8_t victimIp[4]);
void mitmStop();

// Continuous 2.4 GHz nRF24 tools that run on the C5 (where the radio is) and stream a snapshot ~1x a
// second into the local tool (the screens render it unchanged). start/stop forward the command; the
// ingest happens in the link's poll. nrf24 is the channel-activity scanner, mousejack the dongle
// detector. The C5 keeps the W5500 and the nRF24 off the shared SPI bus at the same time.
void nrf24Start();
void nrf24Stop();
void mousejackStart();
void mousejackStop();
// Inject keystrokes into a detected dongle (MouseJack): the C5 transmits the text as HID key frames
// to `addr` on `channel`. Best-effort on vulnerable (unencrypted-keystroke) receivers.
void mousejackInject(const uint8_t addr[5], uint8_t channel, const char* text);

// nRF24 packet sniffer capture: the C5 streams every captured packet and the master writes them to a
// file in /mantis/nrf24. captureStart opens the file and tells the C5 to stream (false if no SD);
// captureStop ends it and closes the file. capturing()/captureFile()/captureCount() are for the screen.
bool mousejackCaptureStart();
void mousejackCaptureStop();
bool mousejackCapturing();
const char* mousejackCaptureFile();
uint32_t mousejackCaptureCount();

// Drive the C5's Sub-GHz radio (CC1101) over the link, for the Sub-GHz screens on the S3: the CC1101
// is on the C5. subghzSetFreq/subghzRssi/subghzLearn/subghzReplay send the command; the C5 runs it
// (learn/replay block a moment) and replies with its status (SubghzStatus), cached here. subghzStatus()
// is the last status received; subghzStatusMs() is when it arrived (0 = never) - a screen waits on it to
// change after sending a command. learn captures an OOK transmission for up to `ms` (returns early on a
// captured frame); replay retransmits the C5's last capture.
void subghzSetFreq(uint32_t hz);
void subghzRssi();
void subghzLearn(uint32_t ms);
void subghzReplay();
void subghzRequest();  // ask for the current status without changing anything
const link::SubghzStatus& subghzStatus();
uint32_t subghzStatusMs();

// Drive the C5's LoRa radio (SX1262) over the link, for the Monitor and Sniffer screens on the S3: the
// SX1262 is on the C5. loraStart brings the one receive mode up on (hz, spreading factor, SX126x
// bandwidth code, sync word); sf == 0 means Auto - sweep the SFs on that frequency to discover a signal.
// Call it again to retune. The C5 streams a LoraSnap ~4x a second (energy + SF-scan result), cached as
// loraStatus(); loraStatusMs() is when the last one arrived (0 = never). On a fixed SF it also streams
// each captured packet as a LoraPkt, kept in a small recent-packets ring here. loraStop frees the radio.
// preamble in symbols; cr the coding rate, 1-4 = 4/5..4/8; ldro the low data rate optimisation, 0 = the
// Semtech rule, 1 = off, 2 = on (see loratool::start); sweep, with sf 0: 0 = listen at each SF (the Monitor),
// 1 = the CAD hop (the Scanner). Packets of up to 255 bytes both ways.
void loraStart(uint32_t hz, uint8_t sf, uint8_t bw, uint8_t sync, uint8_t preamble = 8, uint8_t cr = 1,
               uint8_t ldro = 0, uint8_t sweep = 0);
void loraStop();
const link::LoraStatus& loraStatus();
uint32_t loraStatusMs();

// One captured LoRa packet held in the master's recent ring. loraRecent(0) is the newest.
struct LoraPktInfo {
    int8_t rssi;
    int8_t snr;
    uint8_t crcOk;     // 1 = CRC valid, 0 = CRC failed
    uint8_t len;       // the packet's payload length
    uint8_t data[48];  // the first bytes of the payload (for the on-screen detail; SD logs the full payload)
};
uint32_t loraPktCount();                  // total packets captured since the last start
uint32_t loraPktMs();                     // when the last packet arrived (0 = never)
int loraRecentCount();                    // packets held in the recent ring (<= 8)
const LoraPktInfo& loraRecent(int i);     // i = 0 is the newest

// Every LoRa packet that arrives from the C5, with its whole payload (the ring above keeps only the
// first 48 bytes, and only the last 8): for a consumer that records each one, like the Logger. One sink
// at a time, called on the main loop as the packet is read; nullptr removes it.
using LoraPacketSink = void (*)(const LoraPktInfo& pkt, const uint8_t* payload, uint8_t len);
void setLoraPacketSink(LoraPacketSink sink);
// The Waterfall's band sweep on the C5: n bins (up to 224) from firstHz, stepHz apart, the receiver at the
// SX126x bandwidth code bw; every rowMs a row - the strongest reading per bin, dBm (-128 = none) - goes to
// the sink with the number of sweeps it took. loraStop() ends it; loraStatus() keeps coming meanwhile.
void loraBandStart(uint32_t firstHz, uint32_t stepHz, uint8_t n, uint8_t bw, uint16_t rowMs);
using LoraBandSink = void (*)(const int8_t* dbm, uint8_t n, uint8_t sweeps);
void setLoraBandSink(LoraBandSink sink);
uint32_t loraBandSeq();  // rows received

// Send one LoRa packet from the C5 (own devices only), for the Messaging tool. The receive must be running
// on a fixed SF: the packet goes out on its frequency, SF, bandwidth and sync word, at dbm (the C5 caps it
// to the sub-band's limit) if the duty cycle of the last hour allows it, and the C5 goes back to
// receiving. Its answer is cached here: loraTxSeq() increments when it arrives, loraTxInfo() holds it
// (result: the loratool::TxResult code - 0 sent, 1 busy, 2 duty cycle, 3 not receiving, 4 bad length,
// 5 timeout; the airtime; with the duty cycle, how long until it would fit).
struct LoraTxInfo {
    uint8_t result;
    uint32_t airMs;
    uint32_t waitMs;
};
void loraTx(const uint8_t* data, uint8_t len, int8_t dbm);
uint32_t loraTxSeq();
const LoraTxInfo& loraTxInfo();

// Record every captured packet (full payload) to `path` (e.g. /mantis/lora/<label>.txt) on the S3's SD
// card, for later analysis. loraLogStart opens the file (false if no SD); loraLogStop closes it.
bool loraLogStart(const char* path);
void loraLogStop();
bool loraLogging();
uint32_t loraLogCount();
const char* loraLogFile();

// Frequency sweep from the C5's Sub-GHz analyzer: one RSSI per common band. requestSubghzScan() sends
// the command; the C5 reads RSSI at each frequency (a few tens of ms) and replies; the result is cached
// here. subghzScanMs() is when it last arrived (0 = never) - the analyzer screen re-requests it live.
struct SubghzScanResult {
    uint8_t count;
    uint32_t freq[16];
    int8_t rssi[16];
};
void requestSubghzScan();
const SubghzScanResult& subghzScan();
uint32_t subghzScanMs();

// Move a capture's edges over the link so the S3 (which has the SD card) can save it, and send a saved
// signal back to the C5 to replay. requestSubghzCap() asks the C5 to stream its last capture; the chunks
// land in a buffer, and subghzCapMs() ticks when the transfer completes (0 = never, reset on request).
// sendSubghzCap() streams edges the other way into the C5's capture buffer (then call subghzReplay()).
void requestSubghzCap();
const uint16_t* subghzCapBuf();
int subghzCapN();
uint32_t subghzCapMs();
void sendSubghzCap(const uint16_t* edges, int n);

// Link health for the System screen: pings sent, pongs received, and how long since any frame last
// arrived from the C5 (everHeard() stays false until the first one).
uint32_t pingSent();
uint32_t pongRecv();
uint32_t lastRxAgeMs();
bool everHeard();

}  // namespace mantis::c5
