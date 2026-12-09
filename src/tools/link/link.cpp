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

#include <cstdio>
#include <cstring>

#include "core/console.h"
#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_link.h"
#include "tools/hidden/hidden.h"
#include "tools/link/link.h"
#include "tools/probes/probes.h"
#include "tools/stations/stations.h"
#include "tools/wifiscan/wifiscan.h"

namespace mantis {

namespace {

constexpr uint8_t kCmdGetInfo = 0x01;   // Cmd payload[0]: "tell me your chip, heap and uptime"
constexpr uint8_t kCmdWifiList = 0x02;   // Cmd payload[0]: "scan Wi-Fi and stream me the networks"
constexpr uint8_t kCmdStations = 0x03;   // Cmd payload[0]: "track stations and stream me the devices"
constexpr uint8_t kCmdProbes = 0x04;     // Cmd payload[0]: "log probe requests and stream me the names"
constexpr uint8_t kCmdHidden = 0x05;     // Cmd payload[0]: "look for hidden networks and stream them"

link::Parser g_parser;
HardwareSerial* g_port = nullptr;  // the UART named by the board profile (not fixed to Serial1)
uint32_t g_lastPing = 0;  // when the master last sent a PING
uint32_t g_lastRx = 0;    // when a valid frame last arrived
uint32_t g_pingSent = 0;
uint32_t g_pingRecv = 0;
uint32_t g_pongRecv = 0;
uint32_t g_cmdRecv = 0;    // commands handled (the slave side)
char g_lastResp[64] = "";  // the other board's last reply (the master side)
uint32_t g_lastRespMs = 0;
uint32_t g_wifiNets = 0;   // networks ingested from the C5's Wi-Fi scan (the master side)
uint32_t g_wifiDoneMs = 0; // when the C5's Wi-Fi list last finished
uint32_t g_staDoneMs = 0;  // when the C5's station list last finished
uint32_t g_probeDoneMs = 0;
uint32_t g_hiddenDoneMs = 0;

void sendFrame(uint8_t type, const uint8_t* payload = nullptr, uint8_t len = 0) {
    uint8_t out[300];  // room for a stuffed max-size payload (command lines, output chunks)
    const size_t n = link::encode(type, payload, len, out, sizeof(out));
    if (n && g_port) g_port->write(out, n);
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

// The slave answers a command from the master.
void handleCmd(uint8_t cmd) {
    ++g_cmdRecv;
    if (cmd == kCmdGetInfo) {
        char buf[64];
        int n = snprintf(buf, sizeof(buf), "%s heap=%u up=%lus", ESP.getChipModel(),
                         static_cast<unsigned>(ESP.getFreeHeap()),
                         static_cast<unsigned long>(millis() / 1000));
        if (n < 0) n = 0;
        if (n > 63) n = 63;
        sendFrame(link::Resp, reinterpret_cast<const uint8_t*>(buf), static_cast<uint8_t>(n));
    } else if (cmd == kCmdWifiList) {
        wifiscan::start();  // run one scan pass, then stream the networks to the master
        const uint32_t target = wifiscan::passes() + 1;
        const uint32_t t0 = millis();
        while (wifiscan::passes() < target && millis() - t0 < 15000) {
            wifiscan::poll();
            delay(20);
        }
        wifiscan::stop();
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
    } else if (cmd == kCmdStations) {
        stations::start();  // listen for client devices for a few seconds, then stream them
        const uint32_t t0 = millis();
        while (millis() - t0 < 8000) {
            stations::poll();
            delay(20);
        }
        stations::stop();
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
    } else if (cmd == kCmdProbes) {
        probes::start();  // listen for probe requests for a few seconds, then stream the names
        const uint32_t t0 = millis();
        while (millis() - t0 < 8000) {
            probes::poll();
            delay(20);
        }
        probes::stop();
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
    } else if (cmd == kCmdHidden) {
        hidden::start();  // listen for hidden APs and naming frames for a few seconds, then stream them
        const uint32_t t0 = millis();
        while (millis() - t0 < 8000) {
            hidden::poll();
            delay(20);
        }
        hidden::stop();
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
}

void linkBegin() {
    const hal::LinkDef& l = hal::board().link;
    static HardwareSerial uart(l.uart);  // the GPS holds UART1 on the S3, so the link uses UART2 there
    g_port = &uart;
    g_port->begin(l.baud, SERIAL_8N1, l.rx, l.tx);
    g_parser.reset();
    MLOGI("link", "%s on uart%u tx=%d rx=%d @ %lu", l.master ? "master" : "slave",
          static_cast<unsigned>(l.uart), l.tx, l.rx, static_cast<unsigned long>(l.baud));
}

void linkPoll() {
    const hal::LinkDef& l = hal::board().link;
    const uint32_t now = millis();
    if (l.master && now - g_lastPing >= 1000) {
        g_lastPing = now;
        sendFrame(link::Ping);
        ++g_pingSent;
    }
    while (g_port && g_port->available()) {
        if (g_parser.feed(static_cast<uint8_t>(g_port->read()))) {
            g_lastRx = now;
            const uint8_t t = g_parser.type();
            if (t == link::Ping) {
                ++g_pingRecv;
                if (!l.master) sendFrame(link::Pong);  // the slave answers every ping
            } else if (t == link::Pong) {
                ++g_pongRecv;
            } else if (t == link::Cmd) {
                if (g_parser.length() >= 1) handleCmd(g_parser.payload()[0]);  // the slave executes it
            } else if (t == link::Resp) {
                const uint8_t n = g_parser.length() < 63 ? g_parser.length() : 63;  // the master keeps the reply
                memcpy(g_lastResp, g_parser.payload(), n);
                g_lastResp[n] = '\0';
                g_lastRespMs = now;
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
    out.printf("  role      %s\r\n", l.master ? "master (sends PING)" : "slave (replies PONG)");
    out.printf("  uart%u     tx=%d rx=%d @ %lu baud\r\n", static_cast<unsigned>(l.uart), l.tx, l.rx,
               static_cast<unsigned long>(l.baud));
    out.printf("  link      %s\r\n", linkUp() ? "UP" : "down (no peer yet)");
    out.printf("  ping      sent %lu, received %lu\r\n", static_cast<unsigned long>(g_pingSent),
               static_cast<unsigned long>(g_pingRecv));
    out.printf("  pong      received %lu\r\n", static_cast<unsigned long>(g_pongRecv));
    if (g_cmdRecv) out.printf("  cmd       handled %lu\r\n", static_cast<unsigned long>(g_cmdRecv));
    if (g_lastRespMs) {
        out.printf("  peer info %s (%lu ms ago)\r\n", g_lastResp,
                   static_cast<unsigned long>(millis() - g_lastRespMs));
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
void requestWifiInternal() {
    wifiscan::clear();
    g_wifiNets = 0;
    const uint8_t cmd = kCmdWifiList;
    sendFrame(link::Cmd, &cmd, 1);
}

void requestStationsInternal() {
    stations::clear();
    const uint8_t cmd = kCmdStations;
    sendFrame(link::Cmd, &cmd, 1);
}

void requestProbesInternal() {
    probes::clear();
    const uint8_t cmd = kCmdProbes;
    sendFrame(link::Cmd, &cmd, 1);
}

void requestHiddenInternal() {
    hidden::clear();
    const uint8_t cmd = kCmdHidden;
    sendFrame(link::Cmd, &cmd, 1);
}

void cmdC5Wifi(int, const char* const[], Output& out, void*) {
    if (!hal::board().link.master) {
        out.println("  this board is not the link master");
        return;
    }
    requestWifiInternal();
    out.println("  asked the C5 to scan; in ~15 s run 'wifi' to see its networks");
}

class LinkTool : public Tool {
public:
    const char* id() const override { return "link"; }
    const char* title() const override { return "C5 link"; }
    ToolCategory category() const override { return ToolCategory::System; }
    uint32_t requiredCaps() const override { return hal::CapLink; }

    void begin(CommandTable& commands) override {
        linkBegin();
        commands.add({"link", "[info]", "S3<->C5 link: status, or 'link info' to ask the C5's info", cmdLink,
                      this});
        commands.add({"c5", "<command...>", "Run a console command on the C5 over the link", cmdC5, this});
        commands.add({"c5wifi", "", "Scan Wi-Fi on the C5 and fill this board's table", cmdC5Wifi, this});
    }
    void loop() override { linkPoll(); }
};

}  // namespace

namespace c5 {

bool available() { return hal::has(hal::CapLink) && hal::board().link.master; }
void requestWifi() { requestWifiInternal(); }
void requestStations() { requestStationsInternal(); }
void requestProbes() { requestProbesInternal(); }
void requestHidden() { requestHiddenInternal(); }
uint32_t wifiCount() { return g_wifiNets; }
uint32_t wifiDoneMs() { return g_wifiDoneMs; }

}  // namespace c5

}  // namespace mantis

using mantis::LinkTool;
MANTIS_TOOL(LinkTool)
