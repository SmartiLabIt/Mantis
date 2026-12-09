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

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_link.h"

namespace mantis {

namespace {

link::Parser g_parser;
HardwareSerial* g_port = nullptr;  // the UART named by the board profile (not fixed to Serial1)
uint32_t g_lastPing = 0;  // when the master last sent a PING
uint32_t g_lastRx = 0;    // when a valid frame last arrived
uint32_t g_pingSent = 0;
uint32_t g_pingRecv = 0;
uint32_t g_pongRecv = 0;

void sendFrame(uint8_t type) {
    uint8_t out[8];
    const size_t n = link::encode(type, nullptr, 0, out, sizeof(out));
    if (n && g_port) g_port->write(out, n);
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
            }
        }
    }
}

bool linkUp() { return g_lastRx != 0 && millis() - g_lastRx < 3000; }

void cmdLink(int, const char* const[], Output& out, void*) {
    const hal::LinkDef& l = hal::board().link;
    out.printf("  role      %s\r\n", l.master ? "master (sends PING)" : "slave (replies PONG)");
    out.printf("  uart%u     tx=%d rx=%d @ %lu baud\r\n", static_cast<unsigned>(l.uart), l.tx, l.rx,
               static_cast<unsigned long>(l.baud));
    out.printf("  link      %s\r\n", linkUp() ? "UP" : "down (no peer yet)");
    out.printf("  ping      sent %lu, received %lu\r\n", static_cast<unsigned long>(g_pingSent),
               static_cast<unsigned long>(g_pingRecv));
    out.printf("  pong      received %lu\r\n", static_cast<unsigned long>(g_pongRecv));
    if (g_lastRx) {
        out.printf("  last rx   %lu ms ago\r\n", static_cast<unsigned long>(millis() - g_lastRx));
    }
}

class LinkTool : public Tool {
public:
    const char* id() const override { return "link"; }
    const char* title() const override { return "C5 link"; }
    ToolCategory category() const override { return ToolCategory::System; }
    uint32_t requiredCaps() const override { return hal::CapLink; }

    void begin(CommandTable& commands) override {
        linkBegin();
        commands.add({"link", "", "Inter-board S3<->C5 link status (PING/PONG)", cmdLink, this});
    }
    void loop() override { linkPoll(); }
};

}  // namespace

}  // namespace mantis

using mantis::LinkTool;
MANTIS_TOOL(LinkTool)
