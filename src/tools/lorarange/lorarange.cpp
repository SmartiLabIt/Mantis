// Mantis - tool "lorarange": LoRa Range test. See lorarange.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "lorarange.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <esp_random.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "core/clock.h"
#include "core/files.h"
#include "core/keepawake.h"
#include "core/log.h"
#include "core/tool.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "mantis_geo.h"
#include "mantis_lora_airtime.h"
#include "mantis_loramsg.h"
#include "tools/gps/gps.h"
#include "tools/gps/zones.h"
#include "tools/link/link.h"
#include "tools/loramsg/loramsg.h"

namespace mantis {

namespace rangetest {

namespace {

namespace fr = ::mantis::loramsg;

constexpr uint8_t kBw125 = 0x04;
constexpr uint8_t kSync = 0x12;
constexpr int8_t kTxDbm = 14;
constexpr uint32_t kMinIntervalMs = 3000;
constexpr uint32_t kRestartMs = 2500;
constexpr uint32_t kTxAnswerMs = 8000;
constexpr size_t kPingFrame = fr::kHeaderLen + 2 + fr::kTagLen;   // 23 bytes
constexpr size_t kPongFrame = fr::kHeaderLen + fr::kMaxPong + fr::kTagLen;  // 41 bytes with the position
constexpr char kPrefs[] = "lorarange";

bool g_running = false;
bool g_loaded = false;
uint8_t g_sf = 9;
uint32_t g_lastStartMs = 0;
uint32_t g_changes = 0;

// What the C5 is sending for us (one frame at a time).
enum class Tx : uint8_t { Idle, Ping, Pong };
Tx g_txKind = Tx::Idle;
uint32_t g_txSeqAt = 0, g_txAt = 0;

// The pinger.
bool g_pinging = false;
uint32_t g_nextAt = 0;
uint16_t g_seq = 0, g_sent = 0, g_replied = 0;
Ping g_hist[kHistory];
int g_histN = 0, g_histHead = 0;
int g_pendSlot = -1;       // the ping waiting for its pong (slot in g_hist)
uint32_t g_pendNonce = 0;
uint32_t g_pendDoneAt = 0;  // its TxDone (when the C5 answered)
uint32_t g_pendDeadline = 0;
bool g_pendWaiting = false;
bool g_haveOrigin = false;
double g_originLat = 0, g_originLon = 0;
File g_log;
char g_logPath[64] = "";

// The responder.
uint16_t g_heard = 0;
uint32_t g_heardMs = 0, g_heardFrom = 0;
int8_t g_heardRssi = 0, g_heardSnr = 0;
bool g_pongDue = false;
uint32_t g_pongAt = 0;
fr::PongInfo g_pong;
fr::Dedup g_dedup;

uint32_t freqHz() { return messaging::freqAt(messaging::settings().freqIdx); }

uint32_t airMs(size_t bytes) {
    const bool ldro = lora::ldroRequired(g_sf, 125000);
    return lora::airtimeUs(g_sf, 125000, 1, 8, static_cast<uint8_t>(bytes), true, true, ldro) / 1000u + 1u;
}

void loadSettings() {
    if (g_loaded) return;
    g_loaded = true;
    Preferences p;
    if (p.begin(kPrefs, false)) {
        g_sf = p.getUChar("sf", 9);
        p.end();
    }
    if (g_sf < 7 || g_sf > 12) g_sf = 9;
}

void startRx() {
    c5::loraStart(freqHz(), g_sf, kBw125, kSync);
    g_lastStartMs = millis();
}

int slotOf(int i) { return (g_histHead - g_histN + i + kHistory * 2) % kHistory; }

int addPing(const Ping& p) {
    const int slot = g_histHead;
    if (slot == g_pendSlot) g_pendSlot = -1;
    g_hist[slot] = p;
    g_histHead = (g_histHead + 1) % kHistory;
    if (g_histN < kHistory) ++g_histN;
    ++g_changes;
    return slot;
}

bool fixNow(double& lat, double& lon) {
    const nmea::Fix& f = gps::fix();
    if (!(gps::begun() && gps::receiving() && f.valid)) return false;
    lat = f.lat;
    lon = f.lon;
    return true;
}

int32_t distNow() {
    double lat, lon;
    if (!fixNow(lat, lon)) return -1;
    if (!g_haveOrigin) {  // the start point: where the first fix came after Start
        g_haveOrigin = true;
        g_originLat = lat;
        g_originLon = lon;
    }
    return static_cast<int32_t>(geo::distanceMeters(g_originLat, g_originLon, lat, lon) + 0.5);
}

void utcNow(char* out, size_t n) {
    out[0] = '\0';
    const nmea::Fix& f = gps::fix();
    if (gps::begun() && gps::receiving() && f.hasDate && f.hasTime) {
        snprintf(out, n, "%04u-%02u-%02uT%02u:%02u:%02uZ", f.year, f.month, f.day, f.hour, f.minute, f.second);
        return;
    }
    if (clock::valid()) {
        const time_t t = time(nullptr);
        struct tm u;
        gmtime_r(&t, &u);
        strftime(out, n, "%Y-%m-%dT%H:%M:%SZ", &u);
    }
}

void openLog() {
    g_logPath[0] = '\0';
    if (!sdcard::mount() || !files::newPathIn("lora", "range", "csv", g_logPath, sizeof(g_logPath))) {
        g_logPath[0] = '\0';
        return;
    }
    g_log = SD.open(g_logPath, FILE_WRITE);
    if (!g_log) {
        g_logPath[0] = '\0';
        return;
    }
    g_log.print("utc,latitude,longitude,distance_m,distance_kind,seq,result,reply_ms,rssi_up,snr_up,rssi_down,"
                "snr_down,sf,freq_mhz\r\n");
    g_log.flush();
}

// One row per ping, when its outcome is known. Inside an exclusion zone the position is left out.
void logPing(const Ping& p) {
    if (!g_log) return;
    char utc[24], pos[48] = ",";
    utcNow(utc, sizeof(utc));
    double lat, lon;
    if (fixNow(lat, lon) && zones::inside(lat, lon) < 0) snprintf(pos, sizeof(pos), "%.6f,%.6f", lat, lon);
    char dist[24] = ",";  // distance_m,distance_kind ("units": between the two; "start": from the start point)
    if (p.distM >= 0) snprintf(dist, sizeof(dist), "%ld,%s", static_cast<long>(p.distM), p.betweenUnits ? "units" : "start");
    char line[200];
    if (p.result == Result::Ok)
        snprintf(line, sizeof(line), "%s,%s,%s,%u,ok,%lu,%d,%d,%d,%d,%u,%.3f\r\n", utc, pos, dist, p.seq,
                 static_cast<unsigned long>(p.replyMs), p.rssiUp, p.snrUp, p.rssiDown, p.snrDown, g_sf,
                 freqHz() / 1000000.0);
    else
        snprintf(line, sizeof(line), "%s,%s,%s,%u,%s,,,,,,%u,%.3f\r\n", utc, pos, dist, p.seq,
                 p.result == Result::Lost ? "lost" : (p.result == Result::NoAirtime ? "no_airtime" : "not_sent"),
                 g_sf, freqHz() / 1000000.0);
    g_log.print(line);
    g_log.flush();
}

void finishPing(Result r) {
    if (g_pendSlot >= 0) {
        Ping& p = g_hist[g_pendSlot];
        p.result = r;
        if (r == Result::Ok) ++g_replied;
        logPing(p);
    }
    g_pendSlot = -1;
    g_pendWaiting = false;
    ++g_changes;
}

void handOver(Tx kind, const uint8_t* frame, size_t len) {
    g_txSeqAt = c5::loraTxSeq();  // before sending: the answer moves it on
    c5::loraTx(frame, static_cast<uint8_t>(len), kTxDbm);
    g_txKind = kind;
    g_txAt = millis();
}

void onPacket(const c5::LoraPktInfo& pk, const uint8_t* payload, uint8_t len) {
    if (!g_running || !pk.crcOk) return;
    fr::Header h;
    uint8_t plain[fr::kMaxFrame];
    size_t plen = 0;
    if (!messaging::unsealFrame(payload, len, h, plain, plen) || h.src == messaging::nodeId()) return;
    if (h.type == fr::Ping) {  // another unit pinging: answer how we heard it
        uint16_t seq = 0;
        if (!fr::parsePing(plain, plen, seq)) return;
        const bool dup = g_dedup.seen(h.src, h.nonce);
        if (!dup) {
            ++g_heard;
            g_heardMs = millis();
            g_heardFrom = h.src;
            g_heardRssi = pk.rssi;
            g_heardSnr = pk.snr;
            ++g_changes;
        }
        g_pong.src = h.src;
        g_pong.nonce = h.nonce;
        g_pong.seq = seq;
        g_pong.rssi = pk.rssi;
        g_pong.snr = pk.snr;
        double lat, lon;  // our position, so the pinging unit can tell the distance - never from inside a zone
        g_pong.hasPos = fixNow(lat, lon) && zones::inside(lat, lon) < 0;
        g_pong.latE7 = g_pong.hasPos ? static_cast<int32_t>(lround(lat * 1e7)) : 0;
        g_pong.lonE7 = g_pong.hasPos ? static_cast<int32_t>(lround(lon * 1e7)) : 0;
        g_pongDue = true;
        g_pongAt = millis() + 100 + esp_random() % 200;  // a short random delay: two answering units do not collide
    } else if (h.type == fr::Pong) {  // the answer to our ping
        fr::PongInfo p;
        if (!fr::parsePong(plain, plen, p) || p.src != messaging::nodeId() || g_pendSlot < 0 || p.nonce != g_pendNonce)
            return;
        Ping& ping = g_hist[g_pendSlot];
        ping.rssiUp = p.rssi;
        ping.snrUp = p.snr;
        ping.rssiDown = pk.rssi;
        ping.snrDown = pk.snr;
        ping.replyMs = g_pendWaiting ? millis() - g_pendDoneAt : 0;
        double lat, lon;
        if (p.hasPos && fixNow(lat, lon)) {  // both positions: the distance between the two units
            ping.distM = static_cast<int32_t>(geo::distanceMeters(lat, lon, p.latE7 / 1e7, p.lonE7 / 1e7) + 0.5);
            ping.betweenUnits = true;
            distNow();  // keep the start point too
        } else {
            ping.distM = distNow();
            ping.betweenUnits = false;
        }
        finishPing(Result::Ok);
    }
}

void sendPing(uint32_t now) {
    uint8_t body[2], frame[kPingFrame];
    ++g_seq;
    fr::packPing(g_seq, body);
    g_pendNonce = esp_random();
    const size_t n = messaging::sealFrame(fr::Ping, g_pendNonce, body, sizeof(body), frame);
    Ping p;
    p.seq = g_seq;
    p.result = Result::Pending;
    p.distM = distNow();
    g_pendSlot = addPing(p);
    g_pendWaiting = false;
    ++g_sent;
    if (n == 0) {
        finishPing(Result::Failed);
        return;
    }
    handOver(Tx::Ping, frame, n);
    g_nextAt = now + intervalMs();
}

}  // namespace

void start() {
    loadSettings();
    if (!c5::available()) return;
    c5::setLoraPacketSink(&onPacket);
    g_running = true;
    g_dedup.clear();
    g_heard = 0;
    g_heardMs = 0;
    startRx();
}

void stop() {
    if (!g_running) return;
    setPinging(false);
    g_running = false;
    c5::setLoraPacketSink(nullptr);
    c5::loraStop();
    g_txKind = Tx::Idle;
    g_pongDue = false;
}

bool running() { return g_running; }

void setPinging(bool on) {
    if (on == g_pinging) return;
    if (on) {
        if (!g_running) return;
        g_pinging = true;
        g_sent = g_replied = 0;
        g_seq = 0;
        g_histN = g_histHead = 0;
        g_pendSlot = -1;
        g_haveOrigin = false;
        distNow();  // the start point, if there is a fix now
        openLog();
        g_nextAt = millis();  // the first ping at once
        keepawake::hold(&g_pinging);  // a walk with the screen untouched must not stand the device by
    } else {
        g_pinging = false;
        if (g_pendSlot >= 0) finishPing(Result::Lost);
        if (g_log) g_log.close();
        keepawake::release(&g_pinging);
    }
    ++g_changes;
}

bool pinging() { return g_pinging; }

uint8_t sf() {
    loadSettings();
    return g_sf;
}

void setSf(uint8_t sf) {
    loadSettings();
    if (g_pinging || sf < 7 || sf > 12) return;
    g_sf = sf;
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putUChar("sf", g_sf);
        p.end();
    }
    if (g_running) startRx();
    ++g_changes;
}

uint32_t intervalMs() {
    loadSettings();
    return lora::periodForDutyMs(airMs(kPingFrame), lora::dutyPermilleFor(freqHz()), kMinIntervalMs);
}

uint32_t nextInMs() {
    const uint32_t now = millis();
    return (g_pinging && static_cast<int32_t>(g_nextAt - now) > 0) ? g_nextAt - now : 0;
}

void poll() {
    if (!g_running) return;
    const uint32_t now = millis();
    if (now - g_lastStartMs > kRestartMs && (c5::loraStatusMs() == 0 || now - c5::loraStatusMs() > kRestartMs))
        startRx();

    // A frame handed to the C5: wait for its answer.
    if (g_txKind != Tx::Idle) {
        if (c5::loraTxSeq() != g_txSeqAt) {
            const c5::LoraTxInfo& r = c5::loraTxInfo();
            if (g_txKind == Tx::Ping && g_pendSlot >= 0) {
                if (r.result == 0) {  // on the air: now its pong
                    g_pendWaiting = true;
                    g_pendDoneAt = now;
                    g_pendDeadline = now + 300 + airMs(kPongFrame) + 1200;
                } else if (r.result == 2) {
                    finishPing(Result::NoAirtime);
                    if (r.waitMs) g_nextAt = now + r.waitMs;  // try again when it fits
                } else {
                    finishPing(Result::Failed);
                }
            }
            g_txKind = Tx::Idle;
        } else if (now - g_txAt > kTxAnswerMs) {
            if (g_txKind == Tx::Ping && g_pendSlot >= 0) finishPing(Result::Failed);
            g_txKind = Tx::Idle;
        }
        return;
    }

    // Our pong owed to a pinging unit, then our own ping when it is due and the last one is settled.
    if (g_pongDue && static_cast<int32_t>(now - g_pongAt) >= 0) {
        g_pongDue = false;
        uint8_t body[fr::kMaxPong], frame[kPongFrame];
        const size_t bl = fr::packPong(g_pong, body);
        const size_t n = messaging::sealFrame(fr::Pong, esp_random(), body, bl, frame);
        if (n) {
            handOver(Tx::Pong, frame, n);
            return;
        }
    }
    if (g_pendWaiting && static_cast<int32_t>(now - g_pendDeadline) >= 0) finishPing(Result::Lost);
    if (g_pinging && g_pendSlot < 0 && static_cast<int32_t>(now - g_nextAt) >= 0) sendPing(now);
}

uint16_t sent() { return g_sent; }
uint16_t replied() { return g_replied; }
int historyCount() { return g_histN; }
const Ping& history(int i) {
    if (i < 0) i = 0;
    if (i >= g_histN) i = g_histN > 0 ? g_histN - 1 : 0;
    return g_hist[slotOf(i)];
}
int32_t distanceM() { return g_pinging ? distNow() : -1; }
const char* logPath() { return g_logPath; }
uint16_t heard() { return g_heard; }
uint32_t heardMs() { return g_heardMs; }
int8_t heardRssi() { return g_heardRssi; }
int8_t heardSnr() { return g_heardSnr; }
uint32_t heardFrom() { return g_heardFrom; }
uint32_t changes() { return g_changes; }

const char* resultText(Result r) {
    switch (r) {
    case Result::Pending: return "waiting";
    case Result::Ok: return "ok";
    case Result::Lost: return "lost";
    case Result::NoAirtime: return "no airtime";
    case Result::Failed: return "not sent";
    }
    return "?";
}

}  // namespace rangetest

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdRange(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc >= 2 ? argv[1] : "";
    if (equalsIgnoreCase(sub, "start")) {
        if (!rangetest::running()) rangetest::start();
        rangetest::setPinging(true);
        out.printf("  pinging every %lu s\r\n", static_cast<unsigned long>(rangetest::intervalMs() / 1000));
        return;
    }
    if (equalsIgnoreCase(sub, "stop")) {
        rangetest::setPinging(false);
        rangetest::stop();
        out.println("  stopped");
        return;
    }
    if (equalsIgnoreCase(sub, "listen")) {
        rangetest::start();
        out.println("  answering pings");
        return;
    }
    if (equalsIgnoreCase(sub, "sf") && argc >= 3) {
        rangetest::setSf(static_cast<uint8_t>(atoi(argv[2])));
        out.printf("  SF%u, a ping every %lu s\r\n", rangetest::sf(), static_cast<unsigned long>(rangetest::intervalMs() / 1000));
        return;
    }
    out.printf("  %s, SF%u, a ping every %lu s; sent %u, replied %u; pings heard %u\r\n",
               rangetest::pinging() ? "pinging" : (rangetest::running() ? "answering pings" : "stopped"),
               rangetest::sf(), static_cast<unsigned long>(rangetest::intervalMs() / 1000), rangetest::sent(),
               rangetest::replied(), rangetest::heard());
    const int n = rangetest::historyCount();
    for (int i = n > 8 ? n - 8 : 0; i < n; ++i) {
        const rangetest::Ping& p = rangetest::history(i);
        if (p.result == rangetest::Result::Ok)
            out.printf("   #%u ok in %lu ms: up %d dBm / SNR %d, down %d dBm / SNR %d, distance %ld m%s\r\n", p.seq,
                       static_cast<unsigned long>(p.replyMs), p.rssiUp, p.snrUp, p.rssiDown, p.snrDown,
                       static_cast<long>(p.distM), p.distM < 0 ? " (no fix)" : (p.betweenUnits ? " between the units" : " from the start"));
        else
            out.printf("   #%u %s\r\n", p.seq, rangetest::resultText(p.result));
    }
    out.println("  range start | stop | listen | sf <7-12>");
}

class LoraRangeTool : public Tool {
public:
    const char* id() const override { return "lorarange"; }
    const char* title() const override { return "LoRa Range test"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    void begin(CommandTable& commands) override {
        if (!c5::available()) return;  // the screen and the protocol live on the board that drives the C5
        commands.add({"range", "[start | stop | listen | sf <7-12>]",
                      "LoRa Range test: ping and echo between Mantis units on the Messaging channel", cmdRange, this});
    }
    void loop() override { rangetest::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::LoraRangeTool;
MANTIS_TOOL(LoraRangeTool)
