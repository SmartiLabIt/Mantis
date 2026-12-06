// Mantis - tool "ethernet": wired network through a W5500. See ethernet.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "ethernet.h"

#include <Arduino.h>
#include <ETH.h>
#include <SPI.h>

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"

namespace mantis {

namespace ethernet {

namespace {

Link g_link;
constexpr uint32_t kLinkWaitMs = 8000;  // time to wait for the link and a DHCP address

void say(char* status, size_t statusSize, const char* s) {
    if (status && statusSize) {
        strncpy(status, s, statusSize - 1);
        status[statusSize - 1] = '\0';
    }
}

void copyIp(uint8_t out[4], const IPAddress& ip) {
    for (int i = 0; i < 4; ++i) out[i] = ip[i];
}

// The ESP-IDF SPI host for a board SPI bus. The W5500 shares the SD card's secondary bus.
spi_host_device_t spiHostOf(hal::SpiHost host) {
#if defined(HSPI)
    return host == hal::SpiHost::Secondary ? (spi_host_device_t)HSPI : (spi_host_device_t)FSPI;
#else
    (void)host;
    return (spi_host_device_t)FSPI;
#endif
}

}  // namespace

bool started() { return g_link.started; }
const Link& link() { return g_link; }

void refresh() {
    if (!g_link.started) return;
    g_link.linkUp = ETH.linkUp();
    g_link.hasIp = ETH.hasIP();
    copyIp(g_link.ip, ETH.localIP());
    copyIp(g_link.gw, ETH.gatewayIP());
    copyIp(g_link.mask, ETH.subnetMask());
    copyIp(g_link.dns, ETH.dnsIP());
    g_link.speedMbps = ETH.linkSpeed();
    g_link.fullDuplex = ETH.fullDuplex();
    strncpy(g_link.mac, ETH.macAddress().c_str(), sizeof(g_link.mac) - 1);
    g_link.mac[sizeof(g_link.mac) - 1] = '\0';
}

bool up(char* status, size_t statusSize) {
    const hal::EthernetDef& e = hal::board().ethernet;
    if (e.phy != hal::EthPhy::W5500 || e.cs == hal::kNoPin) {
        say(status, statusSize, "no Ethernet on this board");
        return false;
    }
    if (g_link.started) {
        refresh();
        say(status, statusSize, g_link.hasIp ? "already up" : "up, waiting for a link");
        return true;
    }

    const uint8_t freqMhz = e.spiHz ? (uint8_t)(e.spiHz / 1000000) : ETH_PHY_SPI_FREQ_MHZ;
    const bool ok = ETH.begin(ETH_PHY_W5500, 1, e.cs, e.irq, e.rst, spiHostOf(e.bus.host),
                              e.bus.sck, e.bus.miso, e.bus.mosi, freqMhz);
    if (!ok) {
        say(status, statusSize, "W5500 not found (check wiring)");
        MLOGW("eth", "ETH.begin failed: cs=%d irq=%d rst=%d", e.cs, e.irq, e.rst);
        return false;
    }
    g_link = Link{};
    g_link.started = true;
    MLOGI("eth", "W5500 up on cs=%d, waiting for link/DHCP", e.cs);

    const uint32_t t0 = millis();
    while (millis() - t0 < kLinkWaitMs) {
        if (ETH.linkUp() && ETH.hasIP()) break;
        delay(100);
    }
    refresh();

    char msg[48];
    if (!g_link.linkUp) {
        say(status, statusSize, "no cable / no link");
    } else if (!g_link.hasIp) {
        say(status, statusSize, "link up, no DHCP address yet");
    } else {
        snprintf(msg, sizeof(msg), "got %u.%u.%u.%u", g_link.ip[0], g_link.ip[1], g_link.ip[2],
                 g_link.ip[3]);
        say(status, statusSize, msg);
    }
    MLOGI("eth", "link=%d ip=%u.%u.%u.%u %u Mbps", g_link.linkUp, g_link.ip[0], g_link.ip[1],
          g_link.ip[2], g_link.ip[3], g_link.speedMbps);
    return true;
}

void down() {
    if (g_link.started) ETH.end();
    g_link = Link{};
}

}  // namespace ethernet

// ---- console ----------------------------------------------------------------------------------

namespace {

void printLink(Output& out) {
    const ethernet::Link& l = ethernet::link();
    if (!l.started) {
        out.println("  interface down");
        return;
    }
    if (!l.linkUp) {
        out.println("  started, no link (is the cable in?)");
        return;
    }
    out.printf("  link    up, %u Mbps %s\r\n", l.speedMbps, l.fullDuplex ? "full duplex" : "half duplex");
    out.printf("  MAC     %s\r\n", l.mac);
    if (!l.hasIp) {
        out.println("  no DHCP address yet");
        return;
    }
    out.printf("  IP      %u.%u.%u.%u\r\n", l.ip[0], l.ip[1], l.ip[2], l.ip[3]);
    out.printf("  gateway %u.%u.%u.%u\r\n", l.gw[0], l.gw[1], l.gw[2], l.gw[3]);
    out.printf("  subnet  %u.%u.%u.%u\r\n", l.mask[0], l.mask[1], l.mask[2], l.mask[3]);
    out.printf("  DNS     %u.%u.%u.%u\r\n", l.dns[0], l.dns[1], l.dns[2], l.dns[3]);
}

void cmdEth(int argc, const char* const argv[], Output& out, void*) {
    char status[48];
    if (argc < 2) {
        if (!ethernet::started()) {
            out.println("  bringing the interface up...");
            ethernet::up(status, sizeof(status));
            out.printf("  %s\r\n", status);
        } else {
            ethernet::refresh();
        }
        printLink(out);
        return;
    }
    const char* sub = argv[1];
    if (equalsIgnoreCase(sub, "up")) {
        ethernet::up(status, sizeof(status));
        out.printf("  %s\r\n", status);
        printLink(out);
    } else if (equalsIgnoreCase(sub, "down")) {
        ethernet::down();
        out.println("  interface down");
    } else {
        out.println("usage: eth [up | down]");
    }
}

class EthernetTool : public Tool {
public:
    const char* id() const override { return "ethernet"; }
    const char* title() const override { return "Ethernet"; }
    ToolCategory category() const override { return ToolCategory::Wired; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }

    void begin(CommandTable& commands) override {
        commands.add({"eth", "[up | down]", "Wired network (W5500): bring the link up and show the IP info",
                      cmdEth, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::EthernetTool;
MANTIS_TOOL(EthernetTool)
