// Mantis - tool "reticulum": Reticulum on LoRa, a passive reader and an RNode for a host. See reticulum.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "reticulum.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_random.h>
#include <mbedtls/sha256.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#if __has_include(<Ed25519.h>)
#include <Ed25519.h>  // rweather/Crypto: checks the announces' signatures
#define MANTIS_RNS_VERIFY 1
#else
#define MANTIS_RNS_VERIFY 0
#endif

#include "core/console.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_lora_airtime.h"
#include "mantis_reticulum.h"
#include "tools/link/link.h"

namespace mantis {

namespace reticulumtool {

namespace {

namespace rt = ::mantis::reticulum;

constexpr uint8_t kSync = 0x12;           // 0x1424 in the SX126x registers: the RNode's sync word
constexpr uint32_t kRestartMs = 6000;     // no status from the C5 for this long: start the receive again
constexpr int kTxFrames = 12;             // LoRa frames waiting to go on the air (a packet is one or two)
constexpr uint8_t kTxUnset = 0xFF;

// The LoRa settings of the example RNode interface in Reticulum's own configuration.
const Params kPresets[] = {{867200000u, 125000u, 8, 5}};
const char* const kPresetNames[] = {"RNS example"};
constexpr int kPresetN = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

// The RNode mode survives a reset from the USB port: the host's serial lines reset the S3 (its native USB)
// when the host closes the port, and Reticulum opens it again to reconnect.
RTC_NOINIT_ATTR uint32_t g_rnodeKeep;
constexpr uint32_t kKeepMagic = 0x524E4F44;  // "RNOD"
bool g_resume = false;
uint32_t g_resumeAt = 0;

Params g_p;
bool g_loaded = false;
bool g_running = false;
uint32_t g_lastStartMs = 0;
uint32_t g_changes = 0;

uint32_t g_frames = 0, g_packets = 0, g_masked = 0, g_unreadable = 0;
uint32_t g_types[4] = {};
int g_destN = 0;
int g_logN = 0, g_logHead = 0;
RNode g_rn;
char g_line[48];  // a line typed on the console in RNode mode ("mantis" ends the mode)
size_t g_lineN = 0;
bool g_lineOk = true;

struct TxFrame {
    uint8_t len = 0;
    uint8_t data[rt::kLoraMax] = {};
    bool last = false;  // the end of its packet
};
int g_txHead = 0, g_txN = 0;
bool g_inFlight = false;
uint32_t g_txSeqAt = 0, g_inFlightMs = 0, g_txDueMs = 0;
int g_tries = 0;

// The tables and buffers, in PSRAM (the S3's internal RAM is kept for the rest): made on first use.
struct Big {
    Dest dests[kMaxDests];
    LogLine log[kMaxLog];
    TxFrame tx[kTxFrames];
    rt::Reassembler rx;
    rt::KissDecoder kiss;
    uint8_t out[2 * rt::kHwMtu + 4];  // one KISS frame to the host
    uint8_t sd[rt::kHwMtu + 128];     // what an announce's signature covers
};
Big* g_big = nullptr;
Big& B() {
    if (g_big == nullptr) {
        void* m = heap_caps_malloc(sizeof(Big), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (m == nullptr) m = malloc(sizeof(Big));
        g_big = new (m) Big();
    }
    return *g_big;
}

// ---- settings ----

bool valid(const Params& p) {
    return p.freqHz >= 150000000u && p.freqHz <= 960000000u && p.bwHz >= 7800u && p.bwHz <= 500000u &&
           p.sf >= 5 && p.sf <= 12 && p.cr >= 5 && p.cr <= 8;
}

void loadSettings() {
    if (g_loaded) return;
    g_loaded = true;
    Preferences prefs;
    if (!prefs.begin("reticulum", false)) return;  // read-write: creates the namespace, no error the first time
    Params p;
    p.freqHz = prefs.getUInt("freq", g_p.freqHz);
    p.bwHz = prefs.getUInt("bw", g_p.bwHz);
    p.sf = prefs.getUChar("sf", g_p.sf);
    p.cr = prefs.getUChar("cr", g_p.cr);
    prefs.end();
    if (valid(p)) g_p = p;
}

void saveSettings() {
    Preferences prefs;
    if (!prefs.begin("reticulum", false)) return;
    prefs.putUInt("freq", g_p.freqHz);
    prefs.putUInt("bw", g_p.bwHz);
    prefs.putUChar("sf", g_p.sf);
    prefs.putUChar("cr", g_p.cr);
    prefs.end();
}

// The radio as an RNode sets it up: the SX126x bandwidth at or above the one asked, the preamble and the
// low data rate optimisation worked out from the settings.
void startRadio(const Params& p) {
    const uint8_t code = rt::sx126xBwCode(p.bwHz);
    const uint32_t bw = rt::sx126xBwHz(code);
    const uint8_t cr = p.cr >= 5 && p.cr <= 8 ? p.cr : 5;
    c5::loraStart(p.freqHz, p.sf, code, kSync, static_cast<uint8_t>(rt::preambleSymbols(p.sf, bw, cr)),
                  static_cast<uint8_t>(cr - 4), rt::lowDataRate(p.sf, bw) ? 2 : 1);
    g_lastStartMs = millis();
    B().rx = rt::Reassembler{};
}

// ---- reading ----

void hex(const uint8_t* b, size_t n, char* out) {
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0; i < n; ++i) {
        out[2 * i] = kHex[b[i] >> 4];
        out[2 * i + 1] = kHex[b[i] & 0x0F];
    }
    out[2 * n] = '\0';
}

// A name for the small font: printable ASCII kept, each other UTF-8 character shown as '?'.
void cleanName(const char* in, char* out, size_t cap) {
    size_t n = 0;
    for (const unsigned char* s = reinterpret_cast<const unsigned char*>(in); *s && n + 1 < cap; ++s) {
        if (*s >= 0x20 && *s < 0x7F) out[n++] = static_cast<char>(*s);
        else if (*s >= 0xC0) out[n++] = '?';  // the start of a multi-byte character; its continuation is skipped
    }
    out[n] = '\0';
}

LogLine& addLog() {
    LogLine& l = B().log[g_logHead];
    l = LogLine{};
    g_logHead = (g_logHead + 1) % kMaxLog;
    if (g_logN < kMaxLog) ++g_logN;
    l.ms = millis();
    return l;
}

void sortDests() {
    for (int i = 1; i < g_destN; ++i) {
        const Dest d = B().dests[i];
        int j = i - 1;
        while (j >= 0 && B().dests[j].lastMs < d.lastMs) {
            B().dests[j + 1] = B().dests[j];
            --j;
        }
        B().dests[j + 1] = d;
    }
}

Dest& destFor(const uint8_t hash[16]) {
    for (int i = 0; i < g_destN; ++i)
        if (memcmp(B().dests[i].hash, hash, 16) == 0) return B().dests[i];
    int slot = g_destN < kMaxDests ? g_destN++ : kMaxDests - 1;  // full: the one heard longest ago goes
    B().dests[slot] = Dest{};
    memcpy(B().dests[slot].hash, hash, 16);
    return B().dests[slot];
}

// The destination hash is SHA-256(name hash + identity hash), the identity hash SHA-256(public key) - both
// cut to 16 bytes; the signature is Ed25519 with the second half of the public key.
bool verifyAnnounce(const rt::Packet& p, const rt::AnnounceInfo& a, uint8_t identity[16]) {
    uint8_t h[32];
    mbedtls_sha256(a.publicKey, 64, h, 0);
    memcpy(identity, h, 16);
    uint8_t m[26];
    memcpy(m, a.nameHash, 10);
    memcpy(m + 10, identity, 16);
    mbedtls_sha256(m, sizeof(m), h, 0);
    if (memcmp(h, p.destination, 16) != 0) return false;
#if MANTIS_RNS_VERIFY
    uint8_t* sd = B().sd;
    const size_t n = rt::signedData(p, a, sd, sizeof(B().sd));
    return n != 0 && Ed25519::verify(a.signature, a.publicKey + 32, sd, n);
#else
    return false;
#endif
}

const char* destTypeName(uint8_t t) {
    switch (t & 3) {
    case rt::Single: return "single";
    case rt::Group: return "group";
    case rt::Plain: return "plain";
    default: return "link";
    }
}

void onAnnounce(const rt::Packet& p, int8_t rssi, int8_t snr, bool sent, LogLine& l) {
    rt::AnnounceInfo a;
    if (!rt::parseAnnounce(p, a)) {
        snprintf(l.text, sizeof(l.text), "announce, cut short");
        return;
    }
    uint8_t identity[16];
    const bool ok = verifyAnnounce(p, a, identity);
    Dest& d = destFor(p.destination);
    memcpy(d.identity, identity, 16);
    memcpy(d.nameHash, a.nameHash, 10);
    char raw[33];
    if (rt::displayName(a.appData, a.appDataLen, raw, sizeof(raw))) cleanName(raw, d.name, sizeof(d.name));
    d.lastMs = millis();
    d.local = sent;
    if (!sent) {
        d.rssi = rssi;
        d.snr = snr;
    }
    d.hops = p.hops;
    d.verified = ok;
    d.viaTransport = p.headerType() == 1;
    d.ratchet = a.ratchet != nullptr;
    d.stamped = rt::hasStamp(a.appData, a.appDataLen);
    ++d.announces;
    char h8[9];
    hex(p.destination, 4, h8);
    const char* app = rt::appName(a.nameHash);
    snprintf(l.text, sizeof(l.text), "announce %s%s%s%s%s%s", h8, app[0] ? " " : "", app, d.name[0] ? " \"" : "",
             d.name, d.name[0] ? "\"" : "");
    if (!ok) strlcat(l.text, " - check failed", sizeof(l.text));
    sortDests();
}

void readPacket(const uint8_t* pkt, size_t n, int8_t rssi, int8_t snr, bool sent) {
    ++g_packets;
    ++g_changes;
    LogLine& l = addLog();
    l.rssi = rssi;
    l.sent = sent;
    l.len = static_cast<uint16_t>(n);
    rt::Packet p;
    if (!rt::parsePacket(pkt, n, p)) {
        l.flags = n ? pkt[0] : 0;
        l.hops = n > 1 ? pkt[1] : 0;
        if (p.ifac()) {
            ++g_masked;
            snprintf(l.text, sizeof(l.text), "masked (interface access code)");
        } else {
            ++g_unreadable;
            snprintf(l.text, sizeof(l.text), "not Reticulum (%u bytes)", static_cast<unsigned>(n));
        }
        return;
    }
    l.flags = p.flags;
    l.hops = p.hops;
    ++g_types[p.packetType()];
    if (p.packetType() == rt::Announce) {
        onAnnounce(p, rssi, snr, sent, l);
        return;
    }
    char h8[9];
    hex(p.destination, 4, h8);
    snprintf(l.text, sizeof(l.text), "%s > %s (%s)%s", rt::packetTypeName(p.packetType()), h8,
             destTypeName(p.destType()), p.headerType() == 1 ? " via transport" : "");
}

// ---- RNode: the host side ----

void hostCmd(uint8_t cmd, const uint8_t* d, size_t n) {
    uint8_t* out = B().out;
    const size_t k = rt::kissEncode(cmd, d, n, out, sizeof(B().out));
    if (k) console::writeRaw(out, k);
}
void hostByte(uint8_t cmd, uint8_t v) { hostCmd(cmd, &v, 1); }
void hostU32(uint8_t cmd, uint32_t v) {
    const uint8_t b[4] = {static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8),
                          static_cast<uint8_t>(v)};
    hostCmd(cmd, b, 4);
}

void toHost(const uint8_t* pkt, size_t n, int8_t rssi, int8_t snr) {
    int r = rssi + rt::kRssiOffset;
    if (r < 0) r = 0;
    if (r > 255) r = 255;
    int s = snr * 4;
    if (s > 127) s = 127;
    if (s < -128) s = -128;
    hostByte(rt::CmdStatRssi, static_cast<uint8_t>(r));
    hostByte(rt::CmdStatSnr, static_cast<uint8_t>(static_cast<int8_t>(s)));
    hostCmd(rt::CmdData, pkt, n);
    ++g_rn.fromAir;
    g_rn.lastRssi = rssi;
    g_rn.lastSnr = snr;
}

void clearTx() {
    g_txHead = g_txN = 0;
    g_inFlight = false;
    g_tries = 0;
}

void popFrame() {
    g_txHead = (g_txHead + 1) % kTxFrames;
    --g_txN;
}

void dropPacket() {  // the frame at the head and the rest of its packet
    while (g_txN > 0) {
        const bool last = B().tx[g_txHead].last;
        popFrame();
        if (last) break;
    }
    g_tries = 0;
    ++g_rn.refused;
}

void sendFromHost(const uint8_t* d, size_t n) {
    if (!g_rn.radioOn || n == 0 || n > rt::kHwMtu) {
        ++g_rn.refused;
        return;
    }
    const int frames = rt::split(n) ? 2 : 1;
    if (g_txN + frames > kTxFrames) {
        ++g_rn.queueFull;
        return;
    }
    const uint8_t header = static_cast<uint8_t>((esp_random() & 0xF0) | (rt::split(n) ? rt::kFlagSplit : 0));
    for (int i = 0; i < frames; ++i) {
        TxFrame& f = B().tx[(g_txHead + g_txN) % kTxFrames];
        const size_t part = rt::partLen(n, i);
        f.data[0] = header;
        memcpy(f.data + 1, d + rt::partStart(i), part);
        f.len = static_cast<uint8_t>(1 + part);
        f.last = i == frames - 1;
        ++g_txN;
    }
    readPacket(d, n, 0, 0, true);  // what the host sends is read too
}

void onTxResult(const c5::LoraTxInfo& r) {
    if (g_txN == 0) return;
    const uint32_t now = millis();
    switch (r.result) {
    case 0: {  // on the air
        const bool last = B().tx[g_txHead].last;
        popFrame();
        g_tries = 0;
        if (last) {
            ++g_rn.toAir;
            hostByte(rt::CmdReady, 0x01);
        }
        break;
    }
    case 1:  // busy: the C5 is still sending something else
        if (++g_tries > 50) dropPacket();
        else g_txDueMs = now + 100;
        break;
    case 2:  // the duty cycle: dropped, Reticulum sends again when it needs to
    case 4:  // too long
        dropPacket();
        break;
    default:  // not receiving, timeout
        if (++g_tries > 3) dropPacket();
        else g_txDueMs = now + 500;
        break;
    }
    ++g_changes;
}

bool radioUpNow() {
    return c5::loraStatusMs() != 0 && millis() - c5::loraStatusMs() < 3000 && c5::loraStatus().present &&
           c5::loraStatus().running;
}

void pumpTx() {
    const uint32_t now = millis();
    if (g_inFlight) {
        if (c5::loraTxSeq() != g_txSeqAt) {
            g_inFlight = false;
            onTxResult(c5::loraTxInfo());
        } else if (now - g_inFlightMs > 15000) {
            g_inFlight = false;
            dropPacket();
        }
        if (g_inFlight) return;
    }
    if (g_txN == 0 || !g_rn.radioOn || !radioUpNow() || static_cast<int32_t>(now - g_txDueMs) < 0) return;
    const TxFrame& f = B().tx[g_txHead];
    g_txSeqAt = c5::loraTxSeq();
    c5::loraTx(f.data, f.len, static_cast<int8_t>(g_rn.txDbm == kTxUnset ? 0 : g_rn.txDbm));
    g_inFlight = true;
    g_inFlightMs = now;
}

void radioOn() {
    if (g_rn.p.freqHz == 0 || g_rn.p.bwHz == 0 || g_rn.p.sf == 0 || g_rn.txDbm == kTxUnset) return;
    // Online, the RNode reports the bandwidth it really uses.
    g_rn.p.bwHz = rt::sx126xBwHz(rt::sx126xBwCode(g_rn.p.bwHz));
    startRadio(g_rn.p);
    g_rn.radioOn = true;
}

void radioOff() {
    g_rn.radioOn = false;
    clearTx();
    c5::loraStop();
}

void onHostFrame(uint8_t cmd, const uint8_t* d, size_t n) {
    g_rn.hostMs = millis();
    g_rn.left = false;
    ++g_changes;
    switch (cmd) {
    case rt::CmdData:
        sendFromHost(d, n);
        break;
    case rt::CmdDetect:
        if (n >= 1 && d[0] == rt::kDetectReq) {
            g_rn.detected = true;
            hostByte(rt::CmdDetect, rt::kDetectResp);
        }
        break;
    case rt::CmdFwVersion: {
        const uint8_t v[2] = {rt::kFwMajor, rt::kFwMinor};
        hostCmd(rt::CmdFwVersion, v, 2);
        break;
    }
    case rt::CmdPlatform: hostByte(rt::CmdPlatform, rt::kPlatformEsp32); break;
    case rt::CmdMcu: hostByte(rt::CmdMcu, rt::kMcuEsp32); break;
    case rt::CmdFrequency:
        if (n < 4) break;
        if (rt::be32(d) != 0) {
            g_rn.p.freqHz = rt::be32(d);
            if (g_rn.radioOn) startRadio(g_rn.p);
        }
        hostU32(rt::CmdFrequency, g_rn.p.freqHz);
        break;
    case rt::CmdBandwidth:
        if (n < 4) break;
        if (rt::be32(d) != 0) {
            g_rn.p.bwHz = rt::be32(d);
            if (g_rn.radioOn) {
                g_rn.p.bwHz = rt::sx126xBwHz(rt::sx126xBwCode(g_rn.p.bwHz));
                startRadio(g_rn.p);
            }
        }
        hostU32(rt::CmdBandwidth, g_rn.p.bwHz);
        break;
    case rt::CmdTxPower:
        if (n < 1) break;
        if (d[0] != 0xFF) g_rn.txDbm = d[0] > 22 ? 22 : d[0];  // the SX1262's maximum; the C5 caps it to the band's
        hostByte(rt::CmdTxPower, g_rn.txDbm);
        break;
    case rt::CmdSf:
        if (n < 1) break;
        if (d[0] != 0xFF) {
            g_rn.p.sf = d[0] < 5 ? 5 : d[0] > 12 ? 12 : d[0];
            if (g_rn.radioOn) startRadio(g_rn.p);
        }
        hostByte(rt::CmdSf, g_rn.p.sf);
        break;
    case rt::CmdCr:
        if (n < 1) break;
        if (d[0] != 0xFF) {
            g_rn.p.cr = d[0] < 5 ? 5 : d[0] > 8 ? 8 : d[0];
            if (g_rn.radioOn) startRadio(g_rn.p);
        }
        hostByte(rt::CmdCr, g_rn.p.cr);
        break;
    case rt::CmdRadioState:
        if (n < 1) break;
        if (d[0] == rt::kRadioOn) radioOn();
        else if (d[0] == rt::kRadioOff) radioOff();
        hostByte(rt::CmdRadioState, g_rn.radioOn ? 1 : 0);
        break;
    case rt::CmdStALock:
    case rt::CmdLtALock:  // airtime limits: noted back; the C5 keeps the band's duty cycle anyway
        if (n >= 2) hostCmd(cmd, d, 2);
        break;
    case rt::CmdLeave:
        g_rn.left = true;
        g_rn.detected = false;
        break;
    case rt::CmdRandom: hostByte(rt::CmdRandom, static_cast<uint8_t>(esp_random())); break;
    case rt::CmdReset:
        if (n >= 1 && d[0] == 0xF8) {  // the host asks for a reset: start over, radio off
            radioOff();
            const RNode keep = g_rn;
            g_rn = RNode{};
            g_rn.active = true;
            g_rn.toAir = keep.toAir;
            g_rn.fromAir = keep.fromAir;
            g_rn.p = Params{0, 0, 0, 5};
            g_rn.txDbm = kTxUnset;
        }
        break;
    default: break;  // display, Bluetooth, firmware update...: not on this device
    }
}

void handleLine(const char* line) {
    if (strcmp(line, "mantis") == 0) {
        rnodeStop();
    } else if (strncmp(line, "mantis ", 7) == 0) {
        console::runLine(line + 7);
        console::writeRaw(reinterpret_cast<const uint8_t*>("\r\n"), 2);
    }
}

// A line typed on the console port: "mantis" ends the mode. It counts only at the start of a line (after
// Enter or a FEND), with printable characters, so the packets the host sends never trigger it.
void lineEscape(uint8_t b) {
    if (b == '\r' || b == '\n') {
        if (g_lineOk && g_lineN > 0) {
            g_line[g_lineN] = '\0';
            g_lineN = 0;
            handleLine(g_line);
        }
        g_lineN = 0;
        g_lineOk = true;
        return;
    }
    if (b == rt::kFend) {
        g_lineN = 0;
        g_lineOk = true;
        return;
    }
    if (!g_lineOk) return;
    if (b < 0x20 || b >= 0x7F || g_lineN + 1 >= sizeof(g_line)) {
        g_lineOk = false;
        g_lineN = 0;
        return;
    }
    g_line[g_lineN++] = static_cast<char>(b);
}

void onHostByte(uint8_t b) {
    lineEscape(b);
    if (!g_rn.active) return;  // the line ended the mode
    if (B().kiss.feed(b)) onHostFrame(B().kiss.command(), B().kiss.data(), B().kiss.length());
}

// ---- the air ----

void onPacket(const c5::LoraPktInfo& pk, const uint8_t* payload, uint8_t len) {
    if (!g_running || !pk.crcOk) return;  // an RNode passes on only frames with a good CRC
    ++g_frames;
    ++g_changes;
    if (!B().rx.feed(payload, len)) return;
    if (g_rn.active && g_rn.radioOn) toHost(B().rx.packet(), B().rx.length(), pk.rssi, pk.snr);
    readPacket(B().rx.packet(), B().rx.length(), pk.rssi, pk.snr, false);
}

}  // namespace

// ---- public ----

void start() {
    loadSettings();
    if (!c5::available() || g_running) return;
    c5::setLoraPacketSink(&onPacket);
    g_running = true;
    startRadio(g_p);
    ++g_changes;
}

void stop() {
    if (!g_running) return;
    rnodeStop();
    g_running = false;
    c5::setLoraPacketSink(nullptr);
    c5::loraStop();
    clearTx();
    ++g_changes;
}

void boot() {
    if (esp_reset_reason() == ESP_RST_USB && g_rnodeKeep == kKeepMagic) {
        g_resume = true;
        g_resumeAt = millis() + 1500;  // the link to the C5 is up by then
    } else {
        g_rnodeKeep = 0;
    }
}

void poll() {
    if (g_resume && static_cast<int32_t>(millis() - g_resumeAt) >= 0) {
        g_resume = false;
        rnodeStart();
    }
    if (!g_running) return;
    const uint32_t now = millis();
    const bool want = !g_rn.active || g_rn.radioOn;
    if (want && now - g_lastStartMs > kRestartMs &&
        (c5::loraStatusMs() == 0 || now - c5::loraStatusMs() > kRestartMs))
        startRadio(g_rn.active ? g_rn.p : g_p);
    if (g_rn.active) pumpTx();
}

bool running() { return g_running; }
bool radioUp() { return g_running && radioUpNow(); }

const Params& params() {
    loadSettings();
    return g_p;
}
void setParams(const Params& p) {
    loadSettings();
    if (!valid(p)) return;
    g_p = p;
    saveSettings();
    if (g_running && !g_rn.active) startRadio(g_p);
    ++g_changes;
}
int presetCount() { return kPresetN; }
const char* presetName(int i) { return kPresetNames[i < 0 || i >= kPresetN ? 0 : i]; }
const Params& preset(int i) { return kPresets[i < 0 || i >= kPresetN ? 0 : i]; }
int presetIdx() {
    loadSettings();
    for (int i = 0; i < kPresetN; ++i)
        if (kPresets[i].freqHz == g_p.freqHz && kPresets[i].bwHz == g_p.bwHz && kPresets[i].sf == g_p.sf &&
            kPresets[i].cr == g_p.cr)
            return i;
    return -1;
}

uint32_t frames() { return g_frames; }
uint32_t packets() { return g_packets; }
uint32_t typeCount(uint8_t t) { return g_types[t & 3]; }
uint32_t masked() { return g_masked; }
uint32_t unreadable() { return g_unreadable; }

int destCount() { return g_destN; }
const Dest& dest(int i) { return B().dests[i < 0 ? 0 : i >= kMaxDests ? kMaxDests - 1 : i]; }
const Dest* findDest(const uint8_t hash[16]) {
    for (int i = 0; i < g_destN; ++i)
        if (memcmp(B().dests[i].hash, hash, 16) == 0) return &B().dests[i];
    return nullptr;
}
void destLabel(const Dest& d, char* out, unsigned size) {
    if (d.name[0]) {
        snprintf(out, size, "%s", d.name);
        return;
    }
    char h8[9];
    hex(d.hash, 4, h8);
    const char* app = rt::appName(d.nameHash);
    snprintf(out, size, "%s%s%s", app, app[0] ? " " : "", h8);
}

int logCount() { return g_logN; }
const LogLine& logLine(int i) {
    const int start = g_logN < kMaxLog ? 0 : g_logHead;
    return B().log[(start + i) % kMaxLog];
}

uint32_t changes() { return g_changes; }

bool rnodeStart() {
    if (!c5::available()) return false;
    if (!g_running) start();
    if (g_rn.active) return true;
    g_rn = RNode{};
    g_rn.active = true;
    g_rn.p = Params{0, 0, 0, 5};  // nothing until the host sets it, as on an RNode
    g_rn.txDbm = kTxUnset;
    B().kiss.reset();
    g_lineN = 0;
    g_lineOk = true;
    clearTx();
    c5::loraStop();  // the host turns the radio on with its own settings
    console::setRawInput(&onHostByte);
    g_rnodeKeep = kKeepMagic;
    ++g_changes;
    return true;
}

void rnodeStop() {
    g_rnodeKeep = 0;
    if (!g_rn.active) return;
    g_rn.active = false;
    g_rn.radioOn = false;
    clearTx();
    console::setRawInput(nullptr);
    if (g_running) startRadio(g_p);
    ++g_changes;
}

const RNode& rnode() { return g_rn; }

// An announce made by Reticulum 1.6.2 for an lxmf.delivery destination (see test/test_reticulum).
bool selfTest(const char** detail) {
    static const uint8_t kAnn[] = {
        0x01, 0x00, 0xFA, 0xE3, 0x21, 0xC4, 0x42, 0xE3, 0xC9, 0xBD, 0xCD, 0x7A, 0x3E, 0x79, 0xD8, 0x50, 0xE0, 0x3C,
        0x00, 0x8F, 0x40, 0xC5, 0xAD, 0xB6, 0x8F, 0x25, 0x62, 0x4A, 0xE5, 0xB2, 0x14, 0xEA, 0x76, 0x7A, 0x6E, 0xC9,
        0x4D, 0x82, 0x9D, 0x3D, 0x7B, 0x5E, 0x1A, 0xD1, 0xBA, 0x6F, 0x3E, 0x21, 0x38, 0x28, 0x5F, 0x29, 0xAC, 0xBA,
        0xE1, 0x41, 0xBC, 0xCA, 0xF0, 0xB2, 0x2E, 0x1A, 0x94, 0xD3, 0x4D, 0x0B, 0xC7, 0x36, 0x1E, 0x52, 0x6D, 0x0B,
        0xFE, 0x12, 0xC8, 0x97, 0x94, 0xBC, 0x93, 0x22, 0x96, 0x6D, 0xD7, 0x6E, 0xC6, 0x0B, 0xC3, 0x18, 0xE2, 0xC0,
        0xF0, 0xD9, 0x08, 0x1D, 0x70, 0x78, 0x83, 0xEF, 0x00, 0x6B, 0x2B, 0x61, 0x75, 0xD0, 0x2A, 0x40, 0x9F, 0xE4,
        0x1C, 0xBF, 0x47, 0x56, 0x12, 0xDE, 0xB3, 0xB0, 0x44, 0x70, 0x4C, 0xBD, 0xFA, 0xC3, 0xA8, 0x39, 0x04, 0xEF,
        0xEA, 0xD1, 0x9A, 0x48, 0x4D, 0xA7, 0x48, 0x74, 0xAC, 0xEE, 0x7C, 0xD8, 0x21, 0xA7, 0x50, 0x5D, 0x72, 0x1D,
        0xEA, 0x24, 0x10, 0x80, 0x8B, 0xB5, 0x6E, 0x2E, 0x61, 0xAD, 0x09, 0x60, 0x86, 0x9D, 0x59, 0x03, 0x74, 0x88,
        0xA0, 0x1D, 0xD1, 0x8E, 0x0C, 0x92, 0xC4, 0x0B, 0x4D, 0x61, 0x6E, 0x74, 0x69, 0x73, 0x20, 0x54, 0x65, 0x73,
        0x74, 0xC0, 0xC1, 0x00, 0x60, 0x06, 0x6E, 0x3A, 0x33, 0x64, 0xB8, 0x3E, 0x2B, 0xAA, 0xAA, 0xD9, 0x9F, 0x07,
        0x80, 0x0C};
    static const uint8_t kIdentity[16] = {0xAC, 0xA3, 0x1A, 0xF0, 0x44, 0x1D, 0x81, 0xDB,
                                          0xEC, 0x71, 0xE8, 0x2D, 0xA0, 0xB4, 0xB5, 0xF5};
    rt::Packet p;
    rt::AnnounceInfo a;
    uint8_t id[16];
    if (!rt::parsePacket(kAnn, sizeof(kAnn), p) || !rt::parseAnnounce(p, a)) {
        *detail = "parse";
        return false;
    }
    const bool ok = verifyAnnounce(p, a, id);
    if (memcmp(id, kIdentity, 16) != 0) {
        *detail = "identity hash";
        return false;
    }
    if (!ok) {
        *detail = MANTIS_RNS_VERIFY ? "destination hash or signature" : "no Ed25519 in this build";
        return false;
    }
    char name[33];
    if (!rt::displayName(a.appData, a.appDataLen, name, sizeof(name)) || strcmp(name, "Mantis Test") != 0) {
        *detail = "display name";
        return false;
    }
    static uint8_t bad[sizeof(kAnn)];  // one letter of the name changed: the signature must fail
    memcpy(bad, kAnn, sizeof(kAnn));
    bad[178] ^= 0x01;  // "Mantis Test" -> "Mantis Tdst"
    if (!rt::parsePacket(bad, sizeof(bad), p) || !rt::parseAnnounce(p, a) || verifyAnnounce(p, a, id)) {
        *detail = "a changed announce passed";
        return false;
    }
    *detail = "";
    return true;
}

}  // namespace reticulumtool

namespace {

namespace rtt = ::mantis::reticulumtool;
namespace rt = ::mantis::reticulum;

void printStatus(Output& out) {
    const rtt::Params& p = rtt::params();
    const int pi = rtt::presetIdx();
    out.printf("  %s: %.3f MHz, %g kHz, SF%u, CR 4/%u - %s\r\n", pi >= 0 ? rtt::presetName(pi) : "custom",
               p.freqHz / 1e6, p.bwHz / 1000.0, p.sf, p.cr, rtt::running() ? "listening" : "stopped");
    out.printf("  frames %lu, packets %lu: announce %lu, data %lu, link request %lu, proof %lu; masked %lu, "
               "not Reticulum %lu\r\n",
               static_cast<unsigned long>(rtt::frames()), static_cast<unsigned long>(rtt::packets()),
               static_cast<unsigned long>(rtt::typeCount(rt::Announce)),
               static_cast<unsigned long>(rtt::typeCount(rt::Data)),
               static_cast<unsigned long>(rtt::typeCount(rt::LinkRequest)),
               static_cast<unsigned long>(rtt::typeCount(rt::Proof)), static_cast<unsigned long>(rtt::masked()),
               static_cast<unsigned long>(rtt::unreadable()));
    const rtt::RNode& rn = rtt::rnode();
    if (rn.active)
        out.printf("  RNode: %s, radio %s, %.3f MHz SF%u; sent %lu, received %lu, not sent %lu, queue full %lu\r\n",
                   rn.left ? "host left" : rn.detected ? "host found us" : "no host yet", rn.radioOn ? "on" : "off",
                   rn.p.freqHz / 1e6, rn.p.sf, static_cast<unsigned long>(rn.toAir),
                   static_cast<unsigned long>(rn.fromAir), static_cast<unsigned long>(rn.refused),
                   static_cast<unsigned long>(rn.queueFull));
    for (int i = 0; i < rtt::destCount() && i < 15; ++i) {
        const rtt::Dest& d = rtt::dest(i);
        char label[48], h[33];
        rtt::destLabel(d, label, sizeof(label));
        for (int k = 0; k < 16; ++k) snprintf(h + 2 * k, 3, "%02x", d.hash[k]);
        const char* app = rt::appName(d.nameHash);
        out.printf("   %-24s %s  %s, %u hop%s, %d dBm, %s, %lus ago, %lu announce%s\r\n", label, h,
                   app[0] ? app : "app ?", d.hops, d.hops == 1 ? "" : "s", d.rssi,
                   d.verified ? "signature ok" : "NOT verified", static_cast<unsigned long>((millis() - d.lastMs) / 1000),
                   static_cast<unsigned long>(d.announces), d.announces == 1 ? "" : "s");
    }
    out.println("  reticulum start | stop | preset [n] | set <MHz> <kHz> <SF> <CR> | rnode | log | selftest");
}

void cmdReticulum(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc > 1 ? argv[1] : "";
    if (strcmp(sub, "start") == 0) {
        rtt::start();
        out.println(rtt::running() ? "  listening" : "  the C5 is not connected");
    } else if (strcmp(sub, "stop") == 0) {
        rtt::stop();
        out.println("  stopped");
    } else if (strcmp(sub, "preset") == 0) {
        if (argc > 2) {
            const int i = atoi(argv[2]);
            if (i < 0 || i >= rtt::presetCount()) {
                out.println("  no such preset");
                return;
            }
            rtt::setParams(rtt::preset(i));
        }
        for (int i = 0; i < rtt::presetCount(); ++i) {
            const rtt::Params& p = rtt::preset(i);
            out.printf("  %d %s%s: %.3f MHz, %g kHz, SF%u, CR 4/%u\r\n", i, rtt::presetName(i),
                       rtt::presetIdx() == i ? " (in use)" : "", p.freqHz / 1e6, p.bwHz / 1000.0, p.sf, p.cr);
        }
    } else if (strcmp(sub, "set") == 0) {
        if (argc < 6) {
            out.println("  usage: reticulum set <MHz> <kHz> <SF 5-12> <CR 5-8>, e.g. reticulum set 867.2 125 8 5");
            return;
        }
        rtt::Params p;
        p.freqHz = static_cast<uint32_t>(atof(argv[2]) * 1e6 + 0.5);
        p.bwHz = static_cast<uint32_t>(atof(argv[3]) * 1000.0 + 0.5);
        p.sf = static_cast<uint8_t>(atoi(argv[4]));
        p.cr = static_cast<uint8_t>(atoi(argv[5]));
        if (p.freqHz < 150000000u || p.freqHz > 960000000u || p.bwHz < 7800u || p.bwHz > 500000u || p.sf < 5 ||
            p.sf > 12 || p.cr < 5 || p.cr > 8) {
            out.println("  out of range: 150-960 MHz, 7.8-500 kHz, SF 5-12, CR 5-8");
            return;
        }
        rtt::setParams(p);
        printStatus(out);
    } else if (strcmp(sub, "rnode") == 0) {
        out.println("  RNode mode on this port: open it from Reticulum (RNodeInterface). Type \"mantis\" and Enter "
                    "to come back to the console.");
        if (!rtt::rnodeStart()) out.println("  the C5 is not connected");
    } else if (strcmp(sub, "log") == 0) {
        for (int i = 0; i < rtt::logCount(); ++i) {
            const rtt::LogLine& l = rtt::logLine(i);
            out.printf("   %6lus %s %3u B %u hop%s %4d dBm  %s\r\n", static_cast<unsigned long>(l.ms / 1000),
                       l.sent ? "sent" : "air ", l.len, l.hops, l.hops == 1 ? " " : "s", l.rssi, l.text);
        }
    } else if (strcmp(sub, "selftest") == 0) {
        const char* detail = "";
        const bool ok = rtt::selfTest(&detail);
        out.printf("  announce from Reticulum 1.6.2 (identity hash, destination hash, Ed25519 signature, a changed "
                   "copy refused, name): %s%s%s\r\n",
                   ok ? "PASS" : "FAIL", ok ? "" : " - ", detail);
    } else if (sub[0] == '\0') {
        printStatus(out);
    } else {
        out.println("  reticulum start | stop | preset [n] | set <MHz> <kHz> <SF> <CR> | rnode | log | selftest");
    }
}

class ReticulumTool : public Tool {
public:
    const char* id() const override { return "reticulum"; }
    const char* title() const override { return "Reticulum"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    void begin(CommandTable& commands) override {
        if (!c5::available()) return;  // runs on the board that drives the C5
        rtt::boot();
        commands.add({"reticulum", "[start | stop | preset | set | rnode | log | selftest]",
                      "Reticulum on LoRa: the destinations announced, the traffic; an RNode for a computer",
                      cmdReticulum, this});
    }
    void loop() override { rtt::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::ReticulumTool;
MANTIS_TOOL(ReticulumTool)

#endif  // MANTIS_HAS_DISPLAY
