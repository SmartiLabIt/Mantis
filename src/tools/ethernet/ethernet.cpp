// Mantis - tool "ethernet": wired network through a W5500. See ethernet.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "ethernet.h"

#include <Arduino.h>
#include <ETH.h>
#include <SPI.h>
#include <driver/spi_common.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "core/worker.h"
#include "drivers/cc1101_radio.h"  // the C5 shares one SPI host between the W5500, the nRF24 and CC1101
#include "drivers/nrf24_radio.h"
#include "drivers/sx1262_radio.h"  // ...and the SX1262 LoRa; stop its monitor when taking the bus
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "net/ethl2.h"  // reset the raw-L2 hook when the driver is torn down (new handle on next up)
#include "tools/link/link.h"  // drive the C5's W5500 over the link when this board is the master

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

// On the master (S3) the W5500 lives on the C5: mirror the state the C5 reported (its last EthInfo)
// into g_link, so the Ethernet screen and the `eth` command render the C5's wired link unchanged.
void fillFromPeer() {
    const link::EthStatus& es = c5::ethStatus();
    g_link = Link{};
    g_link.started = es.started != 0;
    g_link.linkUp = es.linkUp != 0;
    g_link.hasIp = es.hasIp != 0;
    g_link.fullDuplex = es.fullDuplex != 0;
    g_link.speedMbps = es.speedMbps;
    memcpy(g_link.ip, es.ip, 4);
    memcpy(g_link.gw, es.gw, 4);
    memcpy(g_link.mask, es.mask, 4);
    memcpy(g_link.dns, es.dns, 4);
    strncpy(g_link.mac, es.mac, sizeof(g_link.mac) - 1);
    g_link.mac[sizeof(g_link.mac) - 1] = '\0';
}

// The ESP-IDF SPI host for a board SPI bus, mapped exactly as the display driver maps it (see
// ui/display.cpp hostOf). The Arduino FSPI/HSPI bus indices are NOT the ESP-IDF spi_host_device_t
// values: on the ESP32-S3 HSPI == 1 while the SPI3 peripheral is SPI3_HOST == 2, so casting the
// index gave SPI2_HOST - the display's host - and the W5500 ran on the display's pins. Map to the
// host enum directly. The W5500 shares the SD card's secondary bus.
spi_host_device_t spiHostOf(hal::SpiHost host) {
#if SOC_SPI_PERIPH_NUM > 2
    return host == hal::SpiHost::Secondary ? SPI3_HOST : SPI2_HOST;
#else
    (void)host;
    return SPI2_HOST;
#endif
}

// The W5500's 25 MHz clock has a harmonic at 1575.000 MHz, 420 kHz from the GPS frequency, and the
// clock runs whenever the chip is out of reset, driver or not. So where the W5500 is on this board, it
// is held in reset whenever the wired link is not up: at start, after down() and after a failed up();
// up() lets it go (ETH.begin pulses the reset line itself). Measured with the GPS on the prototype: its
// jamming indicator read 72-95 with the W5500 running, 13-26 with it in reset.
void holdInReset() {
    const hal::EthernetDef& e = hal::board().ethernet;
    if (c5::available() || e.phy != hal::EthPhy::W5500 || e.rst == hal::kNoPin) return;  // not on this board
    pinMode(e.rst, OUTPUT);
    digitalWrite(e.rst, LOW);
}

}  // namespace

bool started() { return g_link.started; }
const Link& link() { return g_link; }

void refresh() {
    if (c5::available()) {  // ask the C5 for a fresh status; show the last reply (non-blocking, UI task)
        c5::ethRefresh();
        if (c5::ethStatusMs() != 0) fillFromPeer();  // also when the C5 brought its link up by itself
        return;
    }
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

const char* jobText(uint8_t result) {
    switch (result) {
        case link::EthJobOk: return "done";
        case link::EthJobNoChip: return "the W5500 does not answer";
        case link::EthJobNoLink: return "no cable / no link";
        case link::EthJobNoIp: return "link up, no DHCP address";
        case link::EthJobBusy: return "busy with another wired job";
        case link::EthJobRadio: return "a radio tool has the shared bus";
        default: return "stopped";
    }
}

bool upBegin(char* status, size_t statusSize) {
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

    // The W5500 shares the SD card's SPI host on this board, and only one driver can own it. A
    // mounted card is actively using the bus; bringing Ethernet up over it would make the two
    // drivers fight on the SPI hardware and panic. Ask the user to free it first.
    if (sdcard::mounted()) {
        say(status, statusSize, "unmount the SD card first (shared SPI bus)");
        return false;
    }
    // Even with no card, the boot mount attempt leaves the SPI host initialised. Hand the bus over
    // and free the IDF host, so ETH.begin starts from a clean bus it alone owns. On the C5 the nRF24
    // shares this host too, so stop it and free its bus first (it is a no-op on the S3).
    sdcard::releaseBus();
    nrf24radio::yieldBus();
    cc1101radio::yieldBus();   // the CC1101 shares the C5 host too; stop it and free its bus (no-op on S3)
    sx1262radio::yieldBus();   // the SX1262 LoRa shares the C5 host too; stop its monitor (no-op on S3)
    spi_bus_free(spiHostOf(e.bus.host));

    // The bus's pads at the board's drive strength, before the driver sets the bus up and again after
    // (see BusPadsDef): at the chip default the W5500 is read wrong on the C5's wiring.
    hal::busPads(e.bus, e.cs);
    const uint8_t freqMhz = e.spiHz ? (uint8_t)(e.spiHz / 1000000) : ETH_PHY_SPI_FREQ_MHZ;
    const bool ok = ETH.begin(ETH_PHY_W5500, 1, e.cs, e.irq, e.rst, spiHostOf(e.bus.host),
                              e.bus.sck, e.bus.miso, e.bus.mosi, freqMhz);
    if (!ok) {
        // ETH.begin leaves the SPI host and a half-set-up W5500 behind, and ETH.end() does not
        // free the host, so a second attempt would collide on the SPI hardware and panic. Tear it
        // all down so the next try (or the SD card) starts from a clean bus.
        ETH.end();
        ethl2::reset();
        spi_bus_free(spiHostOf(e.bus.host));
        holdInReset();
        say(status, statusSize, "W5500 not found (check wiring)");
        MLOGW("eth", "ETH.begin failed: cs=%d irq=%d rst=%d", e.cs, e.irq, e.rst);
        return false;
    }
    hal::busPads(e.bus, e.cs);
    g_link = Link{};
    g_link.started = true;
    MLOGI("eth", "W5500 up on cs=%d, waiting for link/DHCP", e.cs);
    say(status, statusSize, "started, waiting for the link");
    return true;
}

bool up(char* status, size_t statusSize) {
    if (c5::available()) {  // the W5500 is on the C5: it brings the link up and waits for DHCP itself
        const uint32_t seq = c5::ethJobSeq();
        c5::ethUp();
        if (!c5::waitEthJob(link::EthJobUp, seq, 16000)) {  // on the worker: the main loop reads the reply
            say(status, statusSize, "no answer from the C5");
            return false;
        }
        fillFromPeer();  // the C5 sends its state just before the job's end
        if (c5::ethJobResult() == link::EthJobOk && g_link.hasIp) {
            char msg[48];
            snprintf(msg, sizeof(msg), "got %u.%u.%u.%u", g_link.ip[0], g_link.ip[1], g_link.ip[2],
                     g_link.ip[3]);
            say(status, statusSize, msg);
        } else {
            say(status, statusSize, jobText(c5::ethJobResult()));
        }
        return g_link.started;
    }
    const bool wasUp = g_link.started;
    if (!upBegin(status, statusSize)) return false;
    if (wasUp) return true;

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
    if (c5::available()) {  // take the C5's W5500 down over the link (non-blocking)
        c5::ethDown();
        g_link = Link{};  // the C5 is taking it down; its EthInfo reply confirms the state
        return;
    }
    if (g_link.started) {
        ETH.end();
        ethl2::reset();  // the next bring-up makes a new esp_eth handle; re-install the hook then
        // ETH.end() does not release the SPI host; free it so the SD card can take the shared bus
        // again (it re-initialises the host when it is mounted next).
        spi_bus_free(spiHostOf(hal::board().ethernet.bus.host));
    }
    holdInReset();  // its clock disturbs the GPS: keep it stopped until the next up()
    g_link = Link{};
}

bool chipResponds() {
    if (g_link.started) return true;
    const hal::EthernetDef& e = hal::board().ethernet;
    if (c5::available() || e.phy != hal::EthPhy::W5500 || e.cs == hal::kNoPin) return false;
    SPIClass spi(FSPI);
    spi.begin(e.bus.sck, e.bus.miso, e.bus.mosi, e.cs);
    pinMode(e.cs, OUTPUT);
    digitalWrite(e.cs, HIGH);
    hal::busPads(e.bus, e.cs);
    if (e.rst != hal::kNoPin) {
        pinMode(e.rst, OUTPUT);
        digitalWrite(e.rst, HIGH);  // out of reset; the chip needs about 1 ms for its PLL to lock
        delay(10);
    }
    const uint32_t hz = e.spiHz ? e.spiHz : 8000000;
    spi.beginTransaction(SPISettings(hz, MSBFIRST, SPI_MODE0));
    digitalWrite(e.cs, LOW);
    spi.transfer(0x00);  // address 0x0039 (VERSIONR, common block), high byte
    spi.transfer(0x39);  // low byte
    spi.transfer(0x00);  // control: common block, read, variable length
    const uint8_t version = spi.transfer(0x00);
    digitalWrite(e.cs, HIGH);
    spi.endTransaction();
    spi.end();
    holdInReset();
    return version == 0x04;  // a W5500 always reads 0x04 here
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

// Proxy bring-up is blocking (it waits for the C5's reply), and the reply is read by the link's own
// poll on the main loop - so on the master the console must run it on the worker task, or it would
// block the loop that reads the reply. Returns true if it started there; false to bring up inline
// (the local W5500, e.g. on the C5 itself).
char g_cmdStatus[48] = "";
void cmdUpJob() { ethernet::up(g_cmdStatus, sizeof(g_cmdStatus)); }
bool startRemoteBringUp(Output& out) {
    if (!c5::available()) return false;
    if (worker::start(&cmdUpJob)) out.println("  bringing the C5's wired link up... (run 'eth' for the result)");
    else out.println("  busy (a background job is running)");
    return true;
}

// Raw-read the W5500's VERSIONR register (common block 0x0039, always 0x04) over SPI, bypassing the
// Ethernet driver - a direct test of whether SPI and power reach the chip. Optional args let the
// bring-up sweep without reflashing: "eth probe [hz] [count]". It reads VERSIONR count times in one
// burst (default 8) so a line that is right once but mostly wrong shows up as signal integrity, not
// a dead wire. hz overrides the board's SPI clock for this probe only.
uint8_t readReg(SPIClass& spi, int cs, uint32_t hz, uint16_t addr) {
    spi.beginTransaction(SPISettings(hz, MSBFIRST, SPI_MODE0));
    digitalWrite(cs, LOW);
    spi.transfer((uint8_t)(addr >> 8));    // address high
    spi.transfer((uint8_t)(addr & 0xFF));  // address low
    spi.transfer(0x00);                    // control: common block, read, variable-length
    const uint8_t val = spi.transfer(0x00);
    digitalWrite(cs, HIGH);
    spi.endTransaction();
    return val;
}

void writeReg(SPIClass& spi, int cs, uint32_t hz, uint16_t addr, uint8_t val) {
    spi.beginTransaction(SPISettings(hz, MSBFIRST, SPI_MODE0));
    digitalWrite(cs, LOW);
    spi.transfer((uint8_t)(addr >> 8));    // address high
    spi.transfer((uint8_t)(addr & 0xFF));  // address low
    spi.transfer(0x04);                    // control: common block, write, variable-length
    spi.transfer(val);
    digitalWrite(cs, HIGH);
    spi.endTransaction();
}

// sck/miso/mosi/cs < 0 mean "use the board pin". The pin overrides let the bring-up try, from the
// console and with no rewiring, a MISO/MOSI swap or a different pin assignment, since the SPI pins
// are routed through the GPIO matrix:  eth probe [hz] [count] [sck] [miso] [mosi] [cs]
void ethProbe(Output& out, uint32_t hzArg, int count, int sckArg, int misoArg, int mosiArg,
              int csArg) {
    const hal::EthernetDef& e = hal::board().ethernet;
    if (e.phy != hal::EthPhy::W5500 || e.cs == hal::kNoPin) {
        out.println("  no Ethernet on this board");
        return;
    }
    const int sck = sckArg >= 0 ? sckArg : e.bus.sck;
    const int miso = misoArg >= 0 ? misoArg : e.bus.miso;
    const int mosi = mosiArg >= 0 ? mosiArg : e.bus.mosi;
    const int cs = csArg >= 0 ? csArg : e.cs;

    if (ethernet::started()) ethernet::down();
    sdcard::releaseBus();
    spi_bus_free(ethernet::spiHostOf(e.bus.host));

    SPIClass spi(FSPI);
    spi.begin(sck, miso, mosi, cs);
    pinMode(cs, OUTPUT);
    digitalWrite(cs, HIGH);
    hal::busPads(hal::SpiBus{e.bus.host, static_cast<int8_t>(sck), static_cast<int8_t>(mosi),
                             static_cast<int8_t>(miso)},
                 static_cast<int8_t>(cs));  // as the driver runs it
    if (e.rst != hal::kNoPin) {  // pulse a hardware reset if RST is wired
        pinMode(e.rst, OUTPUT);
        digitalWrite(e.rst, LOW);
        delay(5);
        digitalWrite(e.rst, HIGH);
        delay(60);  // the W5500 needs tens of ms after reset before it answers
    }
    const uint32_t hz = hzArg ? hzArg : (e.spiHz ? e.spiHz : 8000000);
    if (count < 1) count = 1;
    if (count > 32) count = 32;

    // Software reset: write the RST bit of the Mode Register (MR, 0x0000). If the chip is reachable
    // on SPI but stuck (it never got a clean power-on reset without an RST pin), this restarts it.
    writeReg(spi, cs, hz, 0x0000, 0x80);
    delay(5);

    // Write a test byte to a R/W scratch register (SIPR[0], 0x000F) and read it back. A correct
    // read-back means MOSI, MISO, CS and SCK all carry: it isolates the SPI path from the chip's
    // own registers. (If MISO is dead this still fails, since the read-back comes back on MISO.)
    writeReg(spi, cs, hz, 0x000F, 0xAB);
    const uint8_t rb = readReg(spi, cs, hz, 0x000F);
    out.printf("  SIPR write/read-back: wrote 0xAB, read 0x%02X %s\r\n", rb,
               rb == 0xAB ? "(OK)" : "(mismatch)");

    int good = 0;
    uint8_t last = 0x00;
    out.printf("  reads @ %lu Hz:", (unsigned long)hz);
    for (int i = 0; i < count; ++i) {
        last = readReg(spi, cs, hz, 0x0039);  // VERSIONR
        if (last == 0x04) ++good;
        out.printf(" %02X", last);
    }
    out.println("");
    spi.end();
    spi_bus_free(ethernet::spiHostOf(e.bus.host));

    out.printf("  VERSIONR 0x04 (expect) hit %d/%d @ %lu Hz, cs=%d sck=%d miso=%d mosi=%d\r\n", good,
               count, (unsigned long)hz, cs, sck, miso, mosi);
    if (good == count) out.println("  -> chip responds every time: SPI and power are solid");
    else if (good > 0) out.println("  -> chip is alive but intermittent: signal integrity / contact");
    else if (last == 0x00) out.println("  -> all 0: no answer (check power, MISO, CS, common GND)");
    else if (last == 0xFF) out.println("  -> all FF: MISO floating / not powered");
    else out.println("  -> noisy: marginal wiring or clock too fast for this wiring");
}

// Bit-banged SPI byte, mode 0 (clock idle low, sample on the rising edge), MSB first. Pure
// digitalWrite/digitalRead: no SPI peripheral, no GPIO-matrix timing, no clock divider.
uint8_t bbTransfer(int sck, int mosi, int miso, uint8_t v) {
    uint8_t in = 0;
    for (int b = 7; b >= 0; --b) {
        digitalWrite(mosi, (v >> b) & 1);
        delayMicroseconds(3);
        digitalWrite(sck, HIGH);
        in = (uint8_t)((in << 1) | (digitalRead(miso) & 1));
        delayMicroseconds(3);
        digitalWrite(sck, LOW);
    }
    return in;
}

// Bit-bang one byte in an explicit SPI mode. cpol = clock idle level; cpha = 0 sample on the
// leading edge, 1 on the trailing edge. MSB first.
uint8_t bbXfer(int sck, int mosi, int miso, uint8_t v, int cpol, int cpha) {
    uint8_t in = 0;
    for (int b = 7; b >= 0; --b) {
        if (cpha == 0) {
            digitalWrite(mosi, (v >> b) & 1);
            delayMicroseconds(3);
            digitalWrite(sck, !cpol);  // leading edge
            in = (uint8_t)((in << 1) | (digitalRead(miso) & 1));
            delayMicroseconds(3);
            digitalWrite(sck, cpol);   // trailing edge
        } else {
            digitalWrite(sck, !cpol);  // leading edge
            digitalWrite(mosi, (v >> b) & 1);
            delayMicroseconds(3);
            digitalWrite(sck, cpol);   // trailing edge
            in = (uint8_t)((in << 1) | (digitalRead(miso) & 1));
            delayMicroseconds(3);
        }
    }
    return in;
}

// Bit-bang VERSIONR in all four SPI modes, to find the right sampling phase. If one mode reads 0x04
// reliably, the chip responds and the fault was the sampling phase (firmware), not the wiring.
void ethBbScan(Output& out) {
    const hal::EthernetDef& e = hal::board().ethernet;
    if (e.phy != hal::EthPhy::W5500 || e.cs == hal::kNoPin) {
        out.println("  no Ethernet on this board");
        return;
    }
    if (ethernet::started()) ethernet::down();
    sdcard::releaseBus();
    spi_bus_free(ethernet::spiHostOf(e.bus.host));

    const int sck = e.bus.sck, mosi = e.bus.mosi, miso = e.bus.miso, cs = e.cs;
    pinMode(sck, OUTPUT);
    pinMode(mosi, OUTPUT); digitalWrite(mosi, LOW);
    pinMode(miso, INPUT);
    pinMode(cs, OUTPUT);   digitalWrite(cs, HIGH);
    hal::busPads(e.bus, e.cs);
    if (e.rst != hal::kNoPin) {
        pinMode(e.rst, OUTPUT);
        digitalWrite(e.rst, LOW);  delay(5);
        digitalWrite(e.rst, HIGH); delay(100);
    }

    for (int mode = 0; mode < 4; ++mode) {
        const int cpol = (mode >> 1) & 1, cpha = mode & 1;
        digitalWrite(sck, cpol);  // idle level for this mode
        delayMicroseconds(5);
        int good = 0;
        uint8_t last = 0;
        out.printf("  mode %d:", mode);
        for (int i = 0; i < 8; ++i) {
            digitalWrite(cs, LOW);
            delayMicroseconds(3);
            bbXfer(sck, mosi, miso, 0x00, cpol, cpha);
            bbXfer(sck, mosi, miso, 0x39, cpol, cpha);
            bbXfer(sck, mosi, miso, 0x00, cpol, cpha);
            last = bbXfer(sck, mosi, miso, 0x00, cpol, cpha);
            digitalWrite(cs, HIGH);
            delayMicroseconds(5);
            if (last == 0x04) ++good;
            out.printf(" %02X", last);
        }
        out.printf("   -> 0x04 hit %d/8%s\r\n", good, good == 8 ? "  <<< THIS MODE WORKS" : "");
    }
    out.printf("  (sck=%d mosi=%d miso=%d cs=%d)\r\n", sck, mosi, miso, cs);
}

// Read VERSIONR by bit-banging, to tell a firmware/SPI-peripheral fault from a physical one. If
// this reads 0x04 but the hardware SPI does not, the peripheral config was wrong; if this is garbage
// too, the signal is not physically arriving and no firmware change can fix it.
void ethBitbang(Output& out, int count) {
    const hal::EthernetDef& e = hal::board().ethernet;
    if (e.phy != hal::EthPhy::W5500 || e.cs == hal::kNoPin) {
        out.println("  no Ethernet on this board");
        return;
    }
    if (ethernet::started()) ethernet::down();
    sdcard::releaseBus();
    spi_bus_free(ethernet::spiHostOf(e.bus.host));

    const int sck = e.bus.sck, mosi = e.bus.mosi, miso = e.bus.miso, cs = e.cs;
    pinMode(sck, OUTPUT);  digitalWrite(sck, LOW);
    pinMode(mosi, OUTPUT); digitalWrite(mosi, LOW);
    pinMode(miso, INPUT);
    pinMode(cs, OUTPUT);   digitalWrite(cs, HIGH);
    hal::busPads(e.bus, e.cs);
    if (e.rst != hal::kNoPin) {
        pinMode(e.rst, OUTPUT);
        digitalWrite(e.rst, LOW);  delay(5);
        digitalWrite(e.rst, HIGH); delay(100);
    }
    if (count < 1) count = 1;
    if (count > 32) count = 32;

    int good = 0;
    uint8_t last = 0;
    out.print("  bit-bang reads:");
    for (int i = 0; i < count; ++i) {
        digitalWrite(cs, LOW);
        delayMicroseconds(3);
        bbTransfer(sck, mosi, miso, 0x00);  // address 0x0039 high
        bbTransfer(sck, mosi, miso, 0x39);  // address low
        bbTransfer(sck, mosi, miso, 0x00);  // control: common block, read, VDM
        last = bbTransfer(sck, mosi, miso, 0x00);
        digitalWrite(cs, HIGH);
        if (last == 0x04) ++good;
        out.printf(" %02X", last);
        delay(5);
    }
    out.println("");
    out.printf("  VERSIONR 0x04 hit %d/%d (bit-bang) sck=%d mosi=%d miso=%d cs=%d\r\n", good, count,
               sck, mosi, miso, cs);
    if (good == count)
        out.println("  -> bit-bang reads it perfectly: the SPI peripheral/driver config was the fault, not the wiring");
    else if (good > 0)
        out.println("  -> intermittent even bit-banged: the fault is physical (contact/power), not firmware");
    else
        out.println("  -> no answer even bit-banged: signal not arriving; not the SPI peripheral config");
}

void cmdEth(int argc, const char* const argv[], Output& out, void*) {
    char status[48];
    if (argc < 2) {
        if (!ethernet::started()) {
            if (startRemoteBringUp(out)) return;  // master: bring the C5's link up on the worker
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
        if (startRemoteBringUp(out)) return;  // master: bring the C5's link up on the worker
        ethernet::up(status, sizeof(status));
        out.printf("  %s\r\n", status);
        printLink(out);
    } else if (equalsIgnoreCase(sub, "down")) {
        ethernet::down();
        out.println("  interface down");
    } else if (equalsIgnoreCase(sub, "probe")) {
        const uint32_t hz = (argc >= 3) ? (uint32_t)strtoul(argv[2], nullptr, 0) : 0;
        const int count = (argc >= 4) ? atoi(argv[3]) : 8;
        const int sck = (argc >= 5) ? atoi(argv[4]) : -1;
        const int miso = (argc >= 6) ? atoi(argv[5]) : -1;
        const int mosi = (argc >= 7) ? atoi(argv[6]) : -1;
        const int cs = (argc >= 8) ? atoi(argv[7]) : -1;
        ethProbe(out, hz, count, sck, miso, mosi, cs);
    } else if (equalsIgnoreCase(sub, "bitbang") || equalsIgnoreCase(sub, "bb")) {
        const int count = (argc >= 3) ? atoi(argv[2]) : 16;
        ethBitbang(out, count);
    } else if (equalsIgnoreCase(sub, "bbscan")) {
        ethBbScan(out);
    } else {
        out.println("usage: eth [up | down | probe [hz] [count] [sck] [miso] [mosi] [cs] | bitbang [count] | bbscan]");
    }
}

class EthernetTool : public Tool {
public:
    const char* id() const override { return "ethernet"; }
    const char* title() const override { return "Ethernet"; }
    ToolCategory category() const override { return ToolCategory::Wired; }
    uint32_t requiredCaps() const override { return hal::CapEthernet; }

    void begin(CommandTable& commands) override {
        ethernet::holdInReset();  // where the W5500 is on this board: stopped until a wired tool needs it
        commands.add({"eth", "[up | down | probe [hz] [count]]",
                      "Wired network (W5500): bring the link up and show the IP info", cmdEth, this});
    }

    // Keep the C5's wired-link status fresh for the status-bar LAN icon, whichever tool brought the link
    // up. The link is not brought up at start: the W5500 stays in reset (it disturbs the GPS) until a
    // wired tool needs it. Throttled; ethRefresh is non-blocking (the reply is cached in c5::ethStatus()).
    void loop() override {
        if (!c5::available()) return;
        const uint32_t now = millis();
        if (now - lastPoll_ < 2500) return;
        lastPoll_ = now;
        ethernet::refresh();  // asks the C5 and mirrors its last answer, also when a wired job brought it up
    }

private:
    uint32_t lastPoll_ = 0;
};

}  // namespace

}  // namespace mantis

using mantis::EthernetTool;
MANTIS_TOOL(EthernetTool)
