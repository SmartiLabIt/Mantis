// Mantis - tool "lorabeacon": the LoRa test Beacon. See lorabeacon.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "lorabeacon.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <esp_random.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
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

namespace lorabeacon {

namespace {

namespace fr = ::mantis::loramsg;

constexpr uint8_t kBw125 = 0x04;
constexpr uint8_t kSync = 0x12;
constexpr uint32_t kMinIntervalMs = 3000;
constexpr uint32_t kRestartMs = 2500;
constexpr uint32_t kTxAnswerMs = 8000;
constexpr size_t kMaxFrame = fr::kHeaderLen + fr::kMaxBeacon + fr::kTagLen;
constexpr int8_t kPowers[] = {2, 8, 14, 20};
constexpr uint16_t kEvery[] = {0, 10, 30, 60, 300};  // seconds, 0 = Auto
constexpr int kPowerN = static_cast<int>(sizeof(kPowers) / sizeof(kPowers[0]));
constexpr int kEveryN = static_cast<int>(sizeof(kEvery) / sizeof(kEvery[0]));
constexpr char kPrefs[] = "lorabeacon";

bool g_running = false, g_loaded = false;
uint8_t g_sf = 9;
int g_power = 2;   // index into kPowers: 14 dBm
int g_every = 0;   // index into kEvery: Auto
bool g_share = true;
uint32_t g_lastStartMs = 0, g_changes = 0;

// Sending.
bool g_sending = false;
uint16_t g_seq = 0;
uint32_t g_sent = 0, g_notSent = 0;
uint32_t g_nextAt = 0;
bool g_inFlight = false;
uint32_t g_txSeqAt = 0, g_txAt = 0;

// Listening.
Sender g_senders[kMaxSenders];
int g_senderN = 0;
uint32_t g_heard = 0, g_crcErrors = 0;
fr::Dedup g_dedup;

// The CSV.
File g_file;
bool g_rec = false;
char g_path[64] = "";
uint32_t g_recRows = 0;

uint32_t freqHz() { return messaging::freqAt(messaging::settings().freqIdx); }

uint32_t airMs(size_t bytes) {
    const bool ldro = lora::ldroRequired(g_sf, 125000);
    return lora::airtimeUs(g_sf, 125000, 1, 8, static_cast<uint8_t>(bytes), true, true, ldro) / 1000u + 1u;
}

void load() {
    if (g_loaded) return;
    g_loaded = true;
    Preferences p;
    if (p.begin(kPrefs, false)) {  // read-write: creates the namespace, no error the first time
        g_sf = p.getUChar("sf", 9);
        g_power = p.getUChar("power", 2);
        g_every = p.getUChar("every", 0);
        g_share = p.getBool("pos", true);
        p.end();
    }
    if (g_sf < 7 || g_sf > 12) g_sf = 9;
    if (g_power < 0 || g_power >= kPowerN) g_power = 2;
    if (g_every < 0 || g_every >= kEveryN) g_every = 0;
}

void save() {
    Preferences p;
    if (!p.begin(kPrefs, false)) return;
    p.putUChar("sf", g_sf);
    p.putUChar("power", static_cast<uint8_t>(g_power));
    p.putUChar("every", static_cast<uint8_t>(g_every));
    p.putBool("pos", g_share);
    p.end();
}

void startRx() {
    c5::loraStart(freqHz(), g_sf, kBw125, kSync);
    g_lastStartMs = millis();
}

bool fixNow(double& lat, double& lon) {
    const nmea::Fix& f = gps::fix();
    if (!(gps::begun() && gps::receiving() && f.valid)) return false;
    lat = f.lat;
    lon = f.lon;
    return true;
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

Sender& senderFor(uint32_t id) {
    for (int i = 0; i < g_senderN; ++i)
        if (g_senders[i].id == id) return g_senders[i];
    int slot = g_senderN < kMaxSenders ? g_senderN++ : -1;
    if (slot < 0) {  // full: the one heard longest ago goes
        slot = 0;
        for (int i = 1; i < kMaxSenders; ++i)
            if (g_senders[i].lastMs < g_senders[slot].lastMs) slot = i;
    }
    g_senders[slot] = Sender{};
    g_senders[slot].id = id;
    return g_senders[slot];
}

void sortSenders() {  // most recently heard first
    for (int i = 1; i < g_senderN; ++i) {
        const Sender s = g_senders[i];
        int j = i - 1;
        while (j >= 0 && g_senders[j].lastMs < s.lastMs) {
            g_senders[j + 1] = g_senders[j];
            --j;
        }
        g_senders[j + 1] = s;
    }
}

// One row per beacon heard: where it was heard (left out inside an exclusion zone), who sent it, how.
void logBeacon(const Sender& s, uint32_t missed) {
    char utc[24], pos[48] = ",";
    utcNow(utc, sizeof(utc));
    double lat, lon;
    if (fixNow(lat, lon) && zones::inside(lat, lon) < 0) snprintf(pos, sizeof(pos), "%.6f,%.6f", lat, lon);
    char dist[16] = "";
    if (s.distM >= 0) snprintf(dist, sizeof(dist), "%ld", static_cast<long>(s.distM));
    char line[200];
    snprintf(line, sizeof(line), "%s,%s,%08lX,%s,%u,%lu,%d,%d,%s,%d,%u,%.3f\r\n", utc, pos,
             static_cast<unsigned long>(s.id), s.name, s.lastSeq, static_cast<unsigned long>(missed), s.lastRssi,
             s.lastSnr, dist, s.dbm, s.sf, freqHz() / 1e6);
    g_file.print(line);
    g_file.flush();
    ++g_recRows;
}

void onPacket(const c5::LoraPktInfo& pk, const uint8_t* payload, uint8_t len) {
    if (!g_running) return;
    if (!pk.crcOk) {
        ++g_crcErrors;
        ++g_changes;
        return;
    }
    fr::Header h;
    uint8_t plain[fr::kMaxFrame];
    size_t plen = 0;
    if (!messaging::unsealFrame(payload, len, h, plain, plen) || h.type != fr::Beacon || h.src == messaging::nodeId())
        return;
    fr::BeaconInfo b;
    if (!fr::parseBeacon(plain, plen, b) || g_dedup.seen(h.src, h.nonce)) return;
    Sender& s = senderFor(h.src);
    uint32_t missed = 0;
    if (s.got == 0 || static_cast<int16_t>(b.seq - s.lastSeq) <= 0) {  // first heard, or its count went back
        if (s.got) ++s.restarts;
        s.firstSeq = b.seq;
        s.got = 0;
        s.rssiSum = 0;
        s.minRssi = s.maxRssi = pk.rssi;
    } else {
        missed = static_cast<uint16_t>(b.seq - s.lastSeq) - 1u;
    }
    s.lastSeq = b.seq;
    ++s.got;
    strlcpy(s.name, b.name, sizeof(s.name));
    s.lastRssi = pk.rssi;
    s.lastSnr = pk.snr;
    if (pk.rssi < s.minRssi) s.minRssi = pk.rssi;
    if (pk.rssi > s.maxRssi) s.maxRssi = pk.rssi;
    s.rssiSum += pk.rssi;
    s.intervalS = b.intervalS;
    s.dbm = b.dbm;
    s.sf = b.sf;
    s.hasPos = b.hasPos;
    double lat, lon;
    s.distM = (b.hasPos && fixNow(lat, lon))
                  ? static_cast<int32_t>(geo::distanceMeters(lat, lon, b.latE7 / 1e7, b.lonE7 / 1e7) + 0.5)
                  : -1;
    s.lastMs = millis();
    ++g_heard;
    if (g_rec) logBeacon(s, missed);
    sortSenders();
    ++g_changes;
}

void sendBeacon(uint32_t now) {
    fr::BeaconInfo b;
    b.seq = ++g_seq;
    b.intervalS = static_cast<uint16_t>(intervalMs() / 1000);
    b.dbm = effectiveDbm();
    b.sf = g_sf;
    double lat, lon;  // never from inside an exclusion zone
    b.hasPos = g_share && fixNow(lat, lon) && zones::inside(lat, lon) < 0;
    if (b.hasPos) {
        b.latE7 = static_cast<int32_t>(lround(lat * 1e7));
        b.lonE7 = static_cast<int32_t>(lround(lon * 1e7));
    }
    strlcpy(b.name, messaging::settings().name, sizeof(b.name));
    uint8_t body[fr::kMaxBeacon], frame[kMaxFrame];
    const size_t bl = fr::packBeacon(b, body);
    const size_t n = messaging::sealFrame(fr::Beacon, esp_random(), body, bl, frame);
    g_nextAt = now + intervalMs();
    if (n == 0) {
        ++g_notSent;
        return;
    }
    g_txSeqAt = c5::loraTxSeq();  // before sending: the answer moves it on
    c5::loraTx(frame, static_cast<uint8_t>(n), effectiveDbm());
    g_inFlight = true;
    g_txAt = now;
    ++g_changes;
}

}  // namespace

void start() {
    load();
    if (!c5::available() || g_running) return;
    c5::setLoraPacketSink(&onPacket);
    g_running = true;
    g_dedup.clear();
    startRx();
    ++g_changes;
}

void stop() {
    if (!g_running) return;
    setSending(false);
    stopRec();
    g_running = false;
    c5::setLoraPacketSink(nullptr);
    c5::loraStop();
    g_inFlight = false;
    ++g_changes;
}

bool running() { return g_running; }
bool radioUp() { return g_running && c5::loraStatusMs() != 0 && millis() - c5::loraStatusMs() < 3000; }

void poll() {
    if (!g_running) return;
    const uint32_t now = millis();
    if (now - g_lastStartMs > kRestartMs && (c5::loraStatusMs() == 0 || now - c5::loraStatusMs() > kRestartMs))
        startRx();
    if (g_inFlight) {  // a beacon handed to the C5: its answer
        if (c5::loraTxSeq() != g_txSeqAt) {
            const c5::LoraTxInfo& r = c5::loraTxInfo();
            if (r.result == 0) {
                ++g_sent;
            } else {
                ++g_notSent;
                if (r.result == 2 && r.waitMs) g_nextAt = now + r.waitMs;  // the duty cycle: when it fits
            }
            g_inFlight = false;
            ++g_changes;
        } else if (now - g_txAt > kTxAnswerMs) {
            ++g_notSent;
            g_inFlight = false;
            ++g_changes;
        }
        return;
    }
    if (g_sending && static_cast<int32_t>(now - g_nextAt) >= 0) sendBeacon(now);
}

void setSending(bool on) {
    if (on == g_sending) return;
    if (on) {
        if (!g_running) return;
        g_sending = true;
        g_seq = 0;
        g_sent = g_notSent = 0;
        g_nextAt = millis();  // the first at once
        keepawake::hold(&g_sending);  // a beacon left on its own must not stand the device by
    } else {
        g_sending = false;
        keepawake::release(&g_sending);
    }
    ++g_changes;
}

bool sending() { return g_sending; }

uint32_t intervalMs() {
    load();
    const uint32_t duty =
        lora::periodForDutyMs(airMs(kMaxFrame), lora::dutyPermilleFor(freqHz()), kMinIntervalMs);
    const uint32_t set = static_cast<uint32_t>(kEvery[g_every]) * 1000u;
    return set > duty ? set : duty;
}

uint32_t nextInMs() {
    const uint32_t now = millis();
    return (g_sending && static_cast<int32_t>(g_nextAt - now) > 0) ? g_nextAt - now : 0;
}

uint16_t seq() { return g_seq; }
uint32_t sentCount() { return g_sent; }
uint32_t notSent() { return g_notSent; }

int8_t effectiveDbm() {
    load();
    const int8_t cap = lora::maxPowerDbmFor(freqHz());
    int8_t d = kPowers[g_power];
    if (d > cap) d = cap;
    if (d > 22) d = 22;  // the SX1262's own maximum
    return d;
}

uint8_t sf() {
    load();
    return g_sf;
}
void setSf(uint8_t sf) {
    load();
    if (g_sending || sf < 7 || sf > 12) return;
    g_sf = sf;
    save();
    if (g_running) startRx();
    ++g_changes;
}
int8_t dbm() {
    load();
    return kPowers[g_power];
}
void cycleDbm() {
    load();
    if (g_sending) return;
    g_power = (g_power + 1) % kPowerN;
    save();
    ++g_changes;
}
uint16_t everyS() {
    load();
    return kEvery[g_every];
}
void cycleEvery() {
    load();
    if (g_sending) return;
    g_every = (g_every + 1) % kEveryN;
    save();
    ++g_changes;
}
bool sharePos() {
    load();
    return g_share;
}
void setSharePos(bool on) {
    load();
    g_share = on;
    save();
    ++g_changes;
}

int senderCount() { return g_senderN; }
const Sender& sender(int i) { return g_senders[i < 0 ? 0 : i >= kMaxSenders ? kMaxSenders - 1 : i]; }
const Sender* findSender(uint32_t id) {
    for (int i = 0; i < g_senderN; ++i)
        if (g_senders[i].id == id) return &g_senders[i];
    return nullptr;
}
uint32_t heard() { return g_heard; }
uint32_t crcErrors() { return g_crcErrors; }

bool recording() { return g_rec; }

bool startRec() {
    if (g_rec) return true;
    if (!sdcard::mount()) return false;
    if (!files::newPathIn("lora", "beacon", "csv", g_path, sizeof(g_path))) {
        g_path[0] = '\0';
        return false;
    }
    g_file = SD.open(g_path, FILE_WRITE);
    if (!g_file) {
        g_path[0] = '\0';
        return false;
    }
    g_file.print("utc,latitude,longitude,sender,name,seq,missed,rssi_dbm,snr_db,distance_m,sender_dbm,sf,freq_mhz\r\n");
    g_file.flush();
    g_recRows = 0;
    g_rec = true;
    keepawake::hold(&g_rec);  // a walk with the screen untouched must not stand the device by
    MLOGI("lorabeacon", "recording to %s", g_path);
    ++g_changes;
    return true;
}

void stopRec() {
    if (!g_rec) return;
    g_rec = false;
    keepawake::release(&g_rec);
    g_file.flush();
    g_file.close();
    MLOGI("lorabeacon", "saved %lu beacons in %s", static_cast<unsigned long>(g_recRows), g_path);
    ++g_changes;
}

const char* recPath() { return g_path; }
uint32_t recRows() { return g_recRows; }
uint32_t changes() { return g_changes; }

}  // namespace lorabeacon

// ---- console ----------------------------------------------------------------------------------

namespace {

const char* const kUsage =
    "  lorabeacon start | stop | send | stop send | sf <7-12> | power | every | pos on|off | rec | stop rec";

void printStatus(Output& out) {
    const messaging::Settings& m = messaging::settings();
    out.printf("  %s, #%s %.3f MHz SF%u, %d dBm, every %lu s%s; position %s\r\n",
               lorabeacon::sending() ? "sending" : (lorabeacon::running() ? "listening" : "stopped"), m.channel,
               messaging::freqAt(m.freqIdx) / 1e6, lorabeacon::sf(), lorabeacon::effectiveDbm(),
               static_cast<unsigned long>(lorabeacon::intervalMs() / 1000), lorabeacon::everyS() ? "" : " (auto)",
               lorabeacon::sharePos() ? "shared" : "not shared");
    if (lorabeacon::sending() || lorabeacon::sentCount())
        out.printf("  sent %lu (last #%u), not sent %lu\r\n", static_cast<unsigned long>(lorabeacon::sentCount()),
                   lorabeacon::seq(), static_cast<unsigned long>(lorabeacon::notSent()));
    out.printf("  heard %lu beacons; frames with a bad CRC %lu\r\n", static_cast<unsigned long>(lorabeacon::heard()),
               static_cast<unsigned long>(lorabeacon::crcErrors()));
    for (int i = 0; i < lorabeacon::senderCount(); ++i) {
        const lorabeacon::Sender& s = lorabeacon::sender(i);
        out.printf("   %08lX %-15s #%u: %lu of %lu (%lu missed), %d dBm SNR %d (min %d, avg %ld, max %d), "
                   "sent at %d dBm SF%u every %u s, %lus ago",
                   static_cast<unsigned long>(s.id), s.name, s.lastSeq, static_cast<unsigned long>(s.got),
                   static_cast<unsigned long>(s.expected()), static_cast<unsigned long>(s.missed()), s.lastRssi,
                   s.lastSnr, s.minRssi, static_cast<long>(s.got ? s.rssiSum / static_cast<int32_t>(s.got) : 0),
                   s.maxRssi, s.dbm, s.sf, s.intervalS, static_cast<unsigned long>((millis() - s.lastMs) / 1000));
        if (s.distM >= 0) out.printf(", %ld m", static_cast<long>(s.distM));
        out.println(s.restarts ? " (restarted)" : "");
    }
    if (lorabeacon::recording())
        out.printf("  recording to %s, %lu rows\r\n", lorabeacon::recPath(),
                   static_cast<unsigned long>(lorabeacon::recRows()));
    out.println(kUsage);
}

void cmdLoraBeacon(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc >= 2 ? argv[1] : "";
    const char* arg = argc >= 3 ? argv[2] : "";
    if (equalsIgnoreCase(sub, "start")) {
        lorabeacon::start();
        out.println(lorabeacon::running() ? "  listening" : "  the C5 is not connected");
    } else if (equalsIgnoreCase(sub, "stop") && equalsIgnoreCase(arg, "send")) {
        lorabeacon::setSending(false);
        out.println("  not sending");
    } else if (equalsIgnoreCase(sub, "stop") && equalsIgnoreCase(arg, "rec")) {
        lorabeacon::stopRec();
        out.println("  recording stopped");
    } else if (equalsIgnoreCase(sub, "stop")) {
        lorabeacon::stop();
        out.println("  stopped");
    } else if (equalsIgnoreCase(sub, "send")) {
        if (!lorabeacon::running()) lorabeacon::start();
        lorabeacon::setSending(true);
        out.printf("  sending every %lu s\r\n", static_cast<unsigned long>(lorabeacon::intervalMs() / 1000));
    } else if (equalsIgnoreCase(sub, "sf") && arg[0]) {
        lorabeacon::setSf(static_cast<uint8_t>(atoi(arg)));
        printStatus(out);
    } else if (equalsIgnoreCase(sub, "power")) {
        lorabeacon::cycleDbm();
        printStatus(out);
    } else if (equalsIgnoreCase(sub, "every")) {
        lorabeacon::cycleEvery();
        printStatus(out);
    } else if (equalsIgnoreCase(sub, "pos") && arg[0]) {
        lorabeacon::setSharePos(equalsIgnoreCase(arg, "on"));
        printStatus(out);
    } else if (equalsIgnoreCase(sub, "rec")) {
        out.println(lorabeacon::startRec() ? "  recording" : "  no SD card");
    } else if (sub[0] == '\0') {
        printStatus(out);
    } else {
        out.println(kUsage);
    }
}

class LoraBeaconTool : public Tool {
public:
    const char* id() const override { return "lorabeacon"; }
    const char* title() const override { return "LoRa Beacon"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    void begin(CommandTable& commands) override {
        if (!c5::available()) return;  // the screen and the protocol live on the board that drives the C5
        commands.add({"lorabeacon", "[start | stop | send | sf | power | every | pos | rec]",
                      "LoRa test beacon: send one at an interval, hear the others' (Messaging channel)", cmdLoraBeacon,
                      this});
    }
    void loop() override { lorabeacon::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::LoraBeaconTool;
MANTIS_TOOL(LoraBeaconTool)

#endif  // MANTIS_HAS_DISPLAY
