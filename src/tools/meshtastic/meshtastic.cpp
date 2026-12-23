// Mantis - tool "meshtastic": a passive Meshtastic detector and reader. See meshtastic.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "meshtastic.h"

#include <Arduino.h>
#include <Preferences.h>
#include <mbedtls/aes.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/clock.h"
#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_geo.h"
#include "mantis_loramsg.h"
#include "mantis_meshtastic.h"
#include "tools/gps/gps.h"
#include "tools/link/link.h"

namespace mantis {

namespace meshtool {

namespace {

namespace ms = ::mantis::mesh;

constexpr uint32_t kRestartMs = 2500;
constexpr char kPrefs[] = "meshtastic";

bool g_running = false;
bool g_loaded = false;
int g_preset = 0;
uint32_t g_lastStartMs = 0;
uint32_t g_changes = 0;
uint8_t g_key[16];
uint8_t g_publicHash = 8;

uint32_t g_packets = 0, g_readable = 0, g_private = 0;
Node g_nodes[kMaxNodes];
int g_nodeN = 0;
int g_order[kMaxNodes];  // indexes into g_nodes, most recently heard first
bool g_orderDirty = true;
ChatLine g_chat[kMaxChat];
int g_chatN = 0, g_chatHead = 0;
ChannelSeen g_channels[kMaxChannels];
int g_channelN = 0;
::mantis::loramsg::Dedup g_dedup;  // (sender, packet id): a packet relayed by several nodes counts once

uint8_t bwCode(uint32_t bwHz) {
    if (bwHz >= 500000u) return 0x06;
    if (bwHz >= 250000u) return 0x05;
    if (bwHz >= 125000u) return 0x04;
    return 0x03;
}

void loadSettings() {
    if (g_loaded) return;
    g_loaded = true;
    Preferences p;
    if (p.begin(kPrefs, false)) {
        g_preset = p.getUChar("preset", 0);
        p.end();
    }
    if (g_preset < 0 || g_preset >= ms::presetCount()) g_preset = 0;
}

void computeChannel() {
    ms::defaultKey(g_key);
    g_publicHash = ms::channelHash(ms::preset(g_preset).name, g_key, sizeof(g_key));
}

void startRx() {
    const ms::Preset& p = ms::preset(g_preset);
    const uint32_t hz = ms::frequencyHz(p.name, p.bwHz);
    if (hz) c5::loraStart(hz, p.sf, bwCode(p.bwHz), ms::kSync, ms::kPreamble);
    g_lastStartMs = millis();
}

Node& nodeFor(uint32_t num) {
    for (int i = 0; i < g_nodeN; ++i)
        if (g_nodes[i].num == num) return g_nodes[i];
    int slot = g_nodeN;
    if (g_nodeN < kMaxNodes) {
        ++g_nodeN;
    } else {  // full: reuse the one heard longest ago
        slot = 0;
        for (int i = 1; i < g_nodeN; ++i)
            if (g_nodes[i].lastMs < g_nodes[slot].lastMs) slot = i;
    }
    g_nodes[slot] = Node{};
    g_nodes[slot].num = num;
    g_orderDirty = true;
    return g_nodes[slot];
}

void sortNodes() {
    if (!g_orderDirty) return;
    for (int i = 0; i < g_nodeN; ++i) g_order[i] = i;
    for (int i = 1; i < g_nodeN; ++i) {  // insertion sort by last heard, newest first (40 at most)
        const int v = g_order[i];
        int j = i - 1;
        while (j >= 0 && g_nodes[g_order[j]].lastMs < g_nodes[v].lastMs) {
            g_order[j + 1] = g_order[j];
            --j;
        }
        g_order[j + 1] = v;
    }
    g_orderDirty = false;
}

void countChannel(uint8_t hash) {
    for (int i = 0; i < g_channelN; ++i)
        if (g_channels[i].hash == hash) {
            ++g_channels[i].packets;
            g_channels[i].lastMs = millis();
            return;
        }
    if (g_channelN < kMaxChannels) {
        g_channels[g_channelN].hash = hash;
        g_channels[g_channelN].packets = 1;
        g_channels[g_channelN].lastMs = millis();
        ++g_channelN;
    }
}

bool decrypt(const ms::Header& h, const uint8_t* in, size_t len, uint8_t* out) {
    uint8_t nonce[16], stream[16];
    ms::nonceFor(h.id, h.from, nonce);
    size_t off = 0;
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    int rc = mbedtls_aes_setkey_enc(&ctx, g_key, 128);
    if (rc == 0) rc = mbedtls_aes_crypt_ctr(&ctx, len, &off, nonce, stream, in, out);
    mbedtls_aes_free(&ctx);
    return rc == 0;
}

void addChat(const ms::Header& h, const uint8_t* text, size_t n, const c5::LoraPktInfo& pk) {
    ChatLine& c = g_chat[g_chatHead];
    c = ChatLine{};
    c.from = h.from;
    c.to = h.dest;
    const size_t k = n < sizeof(c.text) - 1 ? n : sizeof(c.text) - 1;
    memcpy(c.text, text, k);
    c.text[k] = '\0';
    for (size_t i = 0; i < k; ++i)
        if (static_cast<uint8_t>(c.text[i]) < 0x20) c.text[i] = ' ';
    struct tm t;
    if (clock::local(t)) snprintf(c.time, sizeof(c.time), "%02d:%02d", t.tm_hour, t.tm_min);
    c.rssi = pk.rssi;
    c.snr = pk.snr;
    c.hops = h.hops();
    g_chatHead = (g_chatHead + 1) % kMaxChat;
    if (g_chatN < kMaxChat) ++g_chatN;
}

void onPacket(const c5::LoraPktInfo& pk, const uint8_t* payload, uint8_t len) {
    if (!g_running || !pk.crcOk) return;
    ms::Header h;
    if (!ms::parseHeader(payload, len, h)) return;
    if (g_dedup.seen(h.from, h.id)) return;  // the same packet relayed again
    ++g_packets;
    countChannel(h.channel);
    Node& n = nodeFor(h.from);
    n.lastMs = millis();
    n.rssi = pk.rssi;
    n.snr = pk.snr;
    n.hops = h.hops();
    n.channel = h.channel;
    ++n.packets;
    g_orderDirty = true;
    ++g_changes;
    n.readable = false;
    if (h.channel != g_publicHash) {
        ++g_private;
        return;
    }
    // The public channel: decrypt and read the Data message.
    uint8_t plain[256];
    const size_t plen = len - ms::kHeaderLen;
    ms::Data d;
    if (!decrypt(h, payload + ms::kHeaderLen, plen, plain) || !ms::parseData(plain, plen, d)) {
        ++g_private;  // the hash matched but it does not decode: another key with the same hash
        return;
    }
    ++g_readable;
    n.readable = true;
    n.lastPort = d.portnum;
    if (d.portnum == ms::kPortText && d.payload) {
        addChat(h, d.payload, d.payloadLen, pk);
    } else if (d.portnum == ms::kPortNodeInfo && d.payload) {
        ms::User u;
        if (ms::parseUser(d.payload, d.payloadLen, u)) {
            strlcpy(n.shortName, u.shortName, sizeof(n.shortName));
            strlcpy(n.longName, u.longName, sizeof(n.longName));
            n.hwModel = u.hwModel;
            n.role = u.role;
            n.hasUser = true;
        }
    } else if (d.portnum == ms::kPortPosition && d.payload) {
        ms::Position p;
        if (ms::parsePosition(d.payload, d.payloadLen, p) && p.hasLatLon) {
            n.hasPos = true;
            n.latI = p.latI;
            n.lonI = p.lonI;
            n.alt = p.hasAlt ? p.altitude : 0;
            n.precisionBits = p.precisionBits;
        }
    } else if (d.portnum == ms::kPortTelemetry && d.payload) {
        ms::DeviceMetrics m;
        if (ms::parseTelemetry(d.payload, d.payloadLen, m) && m.has) {
            n.hasMetrics = true;
            n.battery = m.battery;
            n.voltage = m.voltage;
            n.channelUtil = m.channelUtil;
            n.airUtilTx = m.airUtilTx;
            n.uptime = m.uptime;
        }
    }
}

}  // namespace

void start() {
    loadSettings();
    computeChannel();
    if (!c5::available()) return;
    c5::setLoraPacketSink(&onPacket);
    g_running = true;
    startRx();
}

void stop() {
    if (!g_running) return;
    g_running = false;
    c5::setLoraPacketSink(nullptr);
    c5::loraStop();
}

void poll() {
    if (!g_running) return;
    const uint32_t now = millis();
    if (now - g_lastStartMs > kRestartMs && (c5::loraStatusMs() == 0 || now - c5::loraStatusMs() > kRestartMs))
        startRx();
}

bool running() { return g_running; }
bool radioUp() {
    return c5::loraStatusMs() != 0 && millis() - c5::loraStatusMs() < 3000 && c5::loraStatus().present &&
           c5::loraStatus().running;
}

int presetIdx() {
    loadSettings();
    return g_preset;
}

void setPreset(int i) {
    loadSettings();
    if (i < 0 || i >= ms::presetCount()) return;
    g_preset = i;
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putUChar("preset", static_cast<uint8_t>(i));
        p.end();
    }
    computeChannel();
    if (g_running) startRx();
    ++g_changes;
}

const char* presetName() {
    loadSettings();
    return ms::preset(g_preset).name;
}

uint32_t freqHz() {
    loadSettings();
    return ms::frequencyHz(ms::preset(g_preset).name, ms::preset(g_preset).bwHz);
}

uint32_t packets() { return g_packets; }
uint32_t readable() { return g_readable; }
uint32_t privatePkts() { return g_private; }

int nodeCount() { return g_nodeN; }
const Node& node(int i) {
    sortNodes();
    if (i < 0) i = 0;
    if (i >= g_nodeN) i = g_nodeN > 0 ? g_nodeN - 1 : 0;
    return g_nodes[g_order[i]];
}

const Node* findNode(uint32_t num) {
    for (int i = 0; i < g_nodeN; ++i)
        if (g_nodes[i].num == num) return &g_nodes[i];
    return nullptr;
}

void nodeLabel(const Node& n, char* out, unsigned size) {
    if (n.longName[0]) snprintf(out, size, "%s", n.longName);
    else if (n.shortName[0]) snprintf(out, size, "%s", n.shortName);
    else snprintf(out, size, "!%08lx", static_cast<unsigned long>(n.num));
}

int32_t distanceM(const Node& n) {
    const nmea::Fix& f = gps::fix();
    if (!n.hasPos || !(gps::begun() && gps::receiving() && f.valid)) return -1;
    return static_cast<int32_t>(geo::distanceMeters(f.lat, f.lon, n.latI / 1e7, n.lonI / 1e7) + 0.5);
}

int chatCount() { return g_chatN; }
const ChatLine& chat(int i) {
    if (i < 0) i = 0;
    if (i >= g_chatN) i = g_chatN > 0 ? g_chatN - 1 : 0;
    return g_chat[(g_chatHead - g_chatN + i + kMaxChat * 2) % kMaxChat];
}
int channelCount() { return g_channelN; }
const ChannelSeen& channel(int i) { return g_channels[(i >= 0 && i < g_channelN) ? i : 0]; }
uint8_t publicHash() { return g_publicHash; }
uint32_t changes() { return g_changes; }

}  // namespace meshtool

// ---- console ----------------------------------------------------------------------------------

namespace {

// AES-128-CTR against the NIST SP 800-38A F.5.1 vector (two blocks, the counter carrying across bytes):
// checks the decryption the reader uses.
void selfTest(Output& out) {
    const uint8_t key[16] = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    uint8_t ctr[16] = {0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff};
    const uint8_t pt[32] = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96, 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a,
                            0xae, 0x2d, 0x8a, 0x57, 0x1e, 0x03, 0xac, 0x9c, 0x9e, 0xb7, 0x6f, 0xac, 0x45, 0xaf, 0x8e, 0x51};
    const uint8_t ct[32] = {0x87, 0x4d, 0x61, 0x91, 0xb6, 0x20, 0xe3, 0x26, 0x1b, 0xef, 0x68, 0x64, 0x99, 0x0d, 0xb6, 0xce,
                            0x98, 0x06, 0xf6, 0x6b, 0x79, 0x70, 0xfd, 0xff, 0x86, 0x17, 0x18, 0x7b, 0xb9, 0xff, 0xfd, 0xff};
    uint8_t outb[32], stream[16];
    size_t off = 0;
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    mbedtls_aes_setkey_enc(&ctx, key, 128);
    mbedtls_aes_crypt_ctr(&ctx, sizeof(pt), &off, ctr, stream, pt, outb);
    mbedtls_aes_free(&ctx);
    uint8_t dk[16];
    ::mantis::mesh::defaultKey(dk);
    const uint8_t h = ::mantis::mesh::channelHash("LongFast", dk, 16);
    out.printf("  AES-128-CTR (NIST SP 800-38A F.5.1): %s; LongFast channel hash %u (expected 8): %s\r\n",
               memcmp(outb, ct, 32) == 0 ? "PASS" : "FAIL", h, h == 8 ? "PASS" : "FAIL");
}

void cmdMesh(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc >= 2 ? argv[1] : "";
    if (equalsIgnoreCase(sub, "start")) {
        meshtool::start();
        out.printf("  listening: %s, %.4f MHz\r\n", meshtool::presetName(), meshtool::freqHz() / 1000000.0);
        return;
    }
    if (equalsIgnoreCase(sub, "stop")) {
        meshtool::stop();
        out.println("  stopped");
        return;
    }
    if (equalsIgnoreCase(sub, "preset") && argc >= 3) {
        for (int i = 0; i < ::mantis::mesh::presetCount(); ++i)
            if (equalsIgnoreCase(argv[2], ::mantis::mesh::preset(i).name) || atoi(argv[2]) == i + 1) {
                meshtool::setPreset(i);
                out.printf("  %s, %.4f MHz\r\n", meshtool::presetName(), meshtool::freqHz() / 1000000.0);
                return;
            }
        out.println("  presets: LongFast LongSlow LongModerate MediumSlow MediumFast ShortSlow ShortFast ShortTurbo");
        return;
    }
    if (equalsIgnoreCase(sub, "selftest")) {
        selfTest(out);
        return;
    }
    out.printf("  %s, %.4f MHz, %s; packets %lu (public channel %lu, other channels %lu), %d nodes\r\n",
               meshtool::presetName(), meshtool::freqHz() / 1000000.0, meshtool::running() ? "listening" : "stopped",
               static_cast<unsigned long>(meshtool::packets()), static_cast<unsigned long>(meshtool::readable()),
               static_cast<unsigned long>(meshtool::privatePkts()), meshtool::nodeCount());
    for (int i = 0; i < meshtool::nodeCount() && i < 12; ++i) {
        const meshtool::Node& n = meshtool::node(i);
        char label[40];
        meshtool::nodeLabel(n, label, sizeof(label));
        out.printf("   !%08lx %-16s %4d dBm SNR %3d, %u hops, %lus ago, ch 0x%02X%s\r\n", static_cast<unsigned long>(n.num),
                   label, n.rssi, n.snr, n.hops, static_cast<unsigned long>((millis() - n.lastMs) / 1000), n.channel,
                   n.readable ? "" : " (private)");
        if (n.hasUser) {  // short name, hardware, role: the ones known
            const char* parts[3] = {n.shortName, ::mantis::mesh::hwModelName(n.hwModel),
                                    ::mantis::mesh::roleName(n.role)};
            char line[64] = "";
            for (const char* s : parts) {
                if (!s[0]) continue;
                if (line[0]) strlcat(line, ", ", sizeof(line));
                strlcat(line, s, sizeof(line));
            }
            if (line[0]) out.printf("     %s\r\n", line);
        }
        if (n.readable) out.printf("     last: %s\r\n", ::mantis::mesh::portName(n.lastPort));
        if (n.hasPos)
            out.printf("     position %.5f, %.5f, %ld m\r\n", n.latI / 1e7, n.lonI / 1e7, static_cast<long>(n.alt));
        if (n.hasMetrics)
            out.printf("     battery %lu%%, %.2f V, channel %.1f%%, tx %.1f%%, up %lus\r\n",
                       static_cast<unsigned long>(n.battery), n.voltage, n.channelUtil, n.airUtilTx,
                       static_cast<unsigned long>(n.uptime));
    }
    for (int i = 0; i < meshtool::chatCount(); ++i) {
        const meshtool::ChatLine& c = meshtool::chat(i);
        const meshtool::Node* n = meshtool::findNode(c.from);
        char label[40] = "?";
        if (n) meshtool::nodeLabel(*n, label, sizeof(label));
        out.printf("   %5s %s: %s\r\n", c.time, label, c.text);
    }
    out.println("  mesh start | stop | preset <name|1-8> | selftest");
}

class MeshtasticTool : public Tool {
public:
    const char* id() const override { return "meshtastic"; }
    const char* title() const override { return "Meshtastic"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    void begin(CommandTable& commands) override {
        if (!c5::available()) return;  // runs on the board that drives the C5
        commands.add({"mesh", "[start | stop | preset <name|1-8> | selftest]",
                      "Meshtastic: list the nodes heard, read the public channel (passive)", cmdMesh, this});
    }
    void loop() override { meshtool::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::MeshtasticTool;
MANTIS_TOOL(MeshtasticTool)
