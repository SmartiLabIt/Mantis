// Mantis - tool "lorascan": the LoRa Scanner. See lorascan.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "lorascan.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "core/tool.h"
#include "hal/hal.h"
#include "tools/link/link.h"

namespace mantis {

namespace lorascantool {

namespace {

namespace ls = ::mantis::lorascan;

constexpr uint32_t kSettleMs = 300;    // a status sent before the receive was retuned is ignored
constexpr uint32_t kExtendMs = 3500;   // a visit that finds something stays this much longer, once (the C5
                                       // listens 3 s at the SF it found, for a packet to decode)
constexpr uint32_t kRestartMs = 2500;  // no status from the C5 for this long: start the receive again
constexpr uint32_t kMinVisitMs = 1500;

// The tables, in PSRAM (the S3's internal RAM is kept for the rest): made on first use.
struct Big {
    ls::Target targets[ls::kMaxTargets];
    Result results[ls::kMaxTargets];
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

uint8_t g_plan = ls::PlanEu868;
bool g_loaded = false;
int g_n = 0;
bool g_running = false;
uint32_t g_rounds = 0;
uint32_t g_changes = 0;

// The visit in progress.
int g_cur = -1;
int g_next = 0;
uint8_t g_sync = 0;
uint32_t g_visitStart = 0, g_dwell = 0, g_lastStart = 0, g_statusMs = 0;
bool g_got = false, g_extended = false;
uint8_t g_seen = 0, g_dec = 0;
int8_t g_rssi[kSfN];
int8_t g_peak = 0;

Tune g_tune;
bool g_tunePending = false;

void build() {
    g_n = ls::targetsOf(g_plan, B().targets, ls::kMaxTargets);
    for (int i = 0; i < ls::kMaxTargets; ++i) B().results[i] = Result{};
    g_rounds = 0;
    g_cur = -1;
    g_next = 0;
    ++g_changes;
}

void load() {
    if (g_loaded) return;
    g_loaded = true;
    Preferences p;
    if (p.begin("lorascan", false)) {  // read-write: creates the namespace, no error the first time
        g_plan = p.getUChar("plan", ls::PlanEu868);
        p.end();
    }
    if (g_plan >= ls::PlanCount) g_plan = ls::PlanEu868;
    build();
}

void tune(int i) {  // the receive on target i: the SF sweep, with the sync word to try this time
    const ls::Target& t = B().targets[i];
    c5::loraStart(t.freqHz, 0 /*sweep the SFs*/, ls::bwCode(t.bwHz), g_sync, 8, 1, 0, 1 /*the CAD hop*/);
    g_lastStart = millis();
}

void beginVisit(int i, uint32_t now) {
    const ls::Target& t = B().targets[i];
    const Result& r = B().results[i];
    g_cur = i;
    g_sync = t.nSync ? t.sync[r.visits % t.nSync] : 0x12;  // the sync words of the target in turn
    g_visitStart = now;
    g_dwell = 3 * ls::hopCycleMs(t.bwHz) + kSettleMs;  // three passes of the CAD hop
    if (g_dwell < kMinVisitMs) g_dwell = kMinVisitMs;
    g_got = false;
    g_extended = false;
    g_seen = g_dec = 0;
    g_peak = 0;
    for (int8_t& v : g_rssi) v = 0;
    g_statusMs = c5::loraStatusMs();
    tune(i);
    ++g_changes;
}

void endVisit(uint32_t now) {
    Result& r = B().results[g_cur];
    if (g_got) {  // the C5 answered: the visit counts
        ++r.visits;
        for (int s = 0; s < kSfN; ++s) {
            if (!(g_seen & (1u << s))) continue;
            SfStat& st = r.sf[s];
            ++st.seen;
            st.lastMs = now;
            if (g_rssi[s] < 0) st.rssi = g_rssi[s];
            if (g_dec & (1u << s)) {
                ++st.decoded;
                st.decSync = g_sync;
            }
            r.lastMs = now;
        }
        if (g_peak < 0 && (r.peak == 0 || g_peak > r.peak)) r.peak = g_peak;
    }
    g_next = g_cur + 1;
    if (g_next >= g_n) {
        g_next = 0;
        ++g_rounds;
    }
    g_cur = -1;
    ++g_changes;
}

void takeStatus(uint32_t now) {
    if (now - g_visitStart < kSettleMs) return;
    const link::LoraStatus& s = c5::loraStatus();
    const ls::Target& t = B().targets[g_cur];
    if (!s.running || s.sf != 0 || s.freqHz != t.freqHz || s.syncWord != g_sync) return;
    g_got = true;
    g_seen |= s.seenMask;
    g_dec |= s.decodedMask;
    for (int i = 0; i < kSfN; ++i)
        if ((s.seenMask & (1u << i)) && s.sfRssi[i] < 0) g_rssi[i] = s.sfRssi[i];
    if (s.rssiNow < 0 && s.rssiPeak < 0 && (g_peak == 0 || s.rssiPeak > g_peak)) g_peak = s.rssiPeak;
    if (g_seen && !g_extended) {  // something here: listen a while longer, for its SF and its code
        g_dwell += kExtendMs;
        g_extended = true;
    }
}

}  // namespace

void start() {
    load();
    if (!c5::available() || g_running) return;
    g_running = true;
    g_cur = -1;
    ++g_changes;
}

void stop() {
    if (!g_running) return;
    g_running = false;
    g_cur = -1;
    c5::loraStop();
    ++g_changes;
}

void poll() {
    if (!g_running || g_n == 0) return;
    const uint32_t now = millis();
    if (g_cur < 0) {
        beginVisit(g_next < g_n ? g_next : 0, now);
        return;
    }
    if (c5::loraStatusMs() != g_statusMs) {
        g_statusMs = c5::loraStatusMs();
        takeStatus(now);
    }
    if (!g_got && now - g_lastStart > kRestartMs) tune(g_cur);  // the start was missed: send it again
    if (now - g_visitStart >= g_dwell) endVisit(now);
}

bool running() { return g_running; }
bool radioUp() {
    return g_running && c5::loraStatusMs() != 0 && millis() - c5::loraStatusMs() < 3000 && c5::loraStatus().present;
}

uint8_t plan() {
    load();
    return g_plan;
}

void setPlan(uint8_t p) {
    load();
    if (p >= ls::PlanCount) return;
    g_plan = p;
    Preferences prefs;
    if (prefs.begin("lorascan", false)) {
        prefs.putUChar("plan", p);
        prefs.end();
    }
    build();
}

void clear() {
    load();
    for (int i = 0; i < ls::kMaxTargets; ++i) B().results[i] = Result{};
    g_rounds = 0;
    ++g_changes;
}

int targetCount() {
    load();
    return g_n;
}
const ls::Target& target(int i) { return B().targets[i < 0 ? 0 : i >= ls::kMaxTargets ? ls::kMaxTargets - 1 : i]; }
const Result& result(int i) { return B().results[i < 0 ? 0 : i >= ls::kMaxTargets ? ls::kMaxTargets - 1 : i]; }
int current() { return g_running ? g_cur : -1; }
uint8_t currentSync() { return g_sync; }
int progressPct() {
    if (!g_running || g_cur < 0 || g_dwell == 0) return 0;
    const uint32_t d = millis() - g_visitStart;
    return d >= g_dwell ? 100 : static_cast<int>(d * 100 / g_dwell);
}
uint32_t rounds() { return g_rounds; }

int activeCount() {
    load();
    int n = 0;
    for (int i = 0; i < g_n; ++i) n += B().results[i].lastMs != 0 ? 1 : 0;
    return n;
}

int ordered(int* out, int cap) {
    load();
    // Rank: a packet decoded, then LoRa seen, then seen but likely a neighbour's signal, then nothing; the
    // plan order (up the band) within each - the rows do not jump about as the visits go on.
    int rank[ls::kMaxTargets];
    for (int i = 0; i < g_n; ++i) {
        const Finding f = finding(i);
        rank[i] = f.decoded ? 0 : f.any && f.likely < 0 ? 1 : f.any ? 2 : 3;
    }
    int n = 0;
    for (int r = 0; r <= 3; ++r)
        for (int i = 0; i < g_n && n < cap; ++i)
            if (rank[i] == r) out[n++] = i;
    return n;
}

Finding finding(int i) {
    Finding f;
    const Result& r = result(i);
    const ls::Target& t = target(i);
    int best = -1;
    for (int s = 0; s < kSfN; ++s) {
        const SfStat& st = r.sf[s];
        if (st.seen == 0) continue;
        if (best < 0) {
            best = s;
            continue;
        }
        const SfStat& b = r.sf[best];
        if ((st.decoded > 0) != (b.decoded > 0) ? st.decoded > 0 : st.seen > b.seen) best = s;
    }
    if (best < 0) return f;
    f.any = true;
    f.sf = static_cast<uint8_t>(7 + best);
    f.decoded = r.sf[best].decoded > 0;
    f.sync = f.decoded ? r.sf[best].decSync : 0;
    f.nKnown = ls::identify(plan(), t.freqHz, t.bwHz, f.sf, f.sync, f.known, 3);
    if (!f.decoded) {  // a decode on a channel at or next to this one explains it better (see Finding::likely)
        for (int j = 0; j < g_n && f.likely < 0; ++j) {
            if (j == i) continue;
            const ls::Target& o = target(j);
            const Result& ro = result(j);
            const int32_t df = static_cast<int32_t>(o.freqHz - t.freqHz);
            const uint32_t gap = static_cast<uint32_t>(df < 0 ? -df : df);
            const uint32_t wide = o.bwHz > t.bwHz ? o.bwHz : t.bwHz;
            const bool overlap = gap < (o.bwHz + t.bwHz) / 2;
            // Next door: the same chirp slope (bandwidth squared over 2^SF) as the decoded SF there, and at
            // least 10 dB weaker - the skirt of a strong signal, not a network of its own.
            const bool weaker = r.peak < 0 && ro.peak < 0 && r.peak <= ro.peak - 10;
            const bool near = gap < (o.bwHz + t.bwHz) / 2 + wide && weaker;
            if (!overlap && !near) continue;
            for (int s = 0; s < kSfN && f.likely < 0; ++s) {
                if (ro.sf[s].decoded == 0) continue;
                if (overlap) f.likely = j;
                for (int k = 0; k < kSfN && f.likely < 0; ++k) {  // any SF seen here with that slope
                    if (r.sf[k].seen == 0) continue;
                    const uint64_t mine = static_cast<uint64_t>(t.bwHz) * t.bwHz << (7 + s);
                    const uint64_t theirs = static_cast<uint64_t>(o.bwHz) * o.bwHz << (7 + k);
                    if (mine == theirs) f.likely = j;
                }
            }
        }
    }
    return f;
}

void knownName(const ls::Known& k, char* out, size_t n) {
    snprintf(out, n, "%s%s%s", ls::netName(k.net), k.name[0] ? " " : "", k.name);
}

void describe(int i, const Finding& f, char* out, size_t n) {
    if (!f.any) {
        snprintf(out, n, "%s", target(i).label);
        return;
    }
    char nm[40];
    if (f.likely >= 0) {
        const ls::Target& o = target(f.likely);
        snprintf(out, n, "likely %.3f/%g", o.freqHz / 1e6, o.bwHz / 1000.0);
        return;
    }
    if (f.decoded) {
        if (f.nKnown > 0) knownName(f.known[0], out, n);
        else snprintf(out, n, "SF%u, sync 0x%02X", f.sf, f.sync);
        return;
    }
    if (f.nKnown == 1) {
        knownName(f.known[0], nm, sizeof(nm));
        snprintf(out, n, "SF%u: %s?", f.sf, nm);
    } else if (f.nKnown > 1) {
        snprintf(out, n, "SF%u: %s or %s?", f.sf, ls::netName(f.known[0].net), ls::netName(f.known[1].net));
    } else {
        snprintf(out, n, "SF%u, sync unknown", f.sf);
    }
}

uint32_t changes() { return g_changes; }

void handOff(const Tune& t) {
    g_tune = t;
    g_tunePending = true;
}

bool takeHandOff(Tune& t) {
    if (!g_tunePending) return false;
    g_tunePending = false;
    t = g_tune;
    return true;
}

}  // namespace lorascantool

namespace {

namespace lst = ::mantis::lorascantool;
namespace ls = ::mantis::lorascan;

void printStatus(Output& out) {
    out.printf("  %s, %d targets: %s, round %lu", ls::planName(lst::plan()), lst::targetCount(),
               lst::running() ? "scanning" : "stopped", static_cast<unsigned long>(lst::rounds() + 1));
    if (lst::current() >= 0) {
        const ls::Target& t = lst::target(lst::current());
        out.printf(", now %.3f MHz %g kHz sync 0x%02X", t.freqHz / 1e6, t.bwHz / 1000.0, lst::currentSync());
    }
    out.println("");
    int order[ls::kMaxTargets];
    const int no = lst::ordered(order, ls::kMaxTargets);
    for (int k = 0; k < no; ++k) {
        const int i = order[k];
        const ls::Target& t = lst::target(i);
        const lst::Result& r = lst::result(i);
        const lst::Finding f = lst::finding(i);
        char what[48], sfs[32];
        lst::describe(i, f, what, sizeof(what));
        size_t m = 0;
        sfs[0] = '\0';
        for (int s = 0; s < lst::kSfN; ++s) {
            const lst::SfStat& st = r.sf[s];
            if (st.seen == 0) continue;
            m += static_cast<size_t>(snprintf(sfs + m, sizeof(sfs) - m, "%s%d%s", m ? " " : "", 7 + s,
                                              st.decoded ? "+" : ""));
            if (m >= sizeof(sfs)) break;
        }
        out.printf("   %8.3f %6g kHz  %-8s %4d dBm  %3lu visits  %s\r\n", t.freqHz / 1e6, t.bwHz / 1000.0,
                   sfs[0] ? sfs : "-", r.peak, static_cast<unsigned long>(r.visits), what);
    }
    out.println("  SF list: 9 = LoRa seen at SF9, 9+ = a packet also decoded with the sync word of a network there");
    out.println("  lorascan start | stop | plan [eu868 | us915 | eu433] | clear");
}

void cmdLorascan(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc > 1 ? argv[1] : "";
    if (strcmp(sub, "start") == 0) {
        lst::start();
        out.println(lst::running() ? "  scanning" : "  the C5 is not connected");
    } else if (strcmp(sub, "stop") == 0) {
        lst::stop();
        out.println("  stopped");
    } else if (strcmp(sub, "plan") == 0) {
        if (argc > 2) {
            uint8_t p = ls::PlanCount;
            if (equalsIgnoreCase(argv[2], "eu868") || strcmp(argv[2], "0") == 0) p = ls::PlanEu868;
            else if (equalsIgnoreCase(argv[2], "us915") || strcmp(argv[2], "1") == 0) p = ls::PlanUs915;
            else if (equalsIgnoreCase(argv[2], "eu433") || strcmp(argv[2], "2") == 0) p = ls::PlanEu433;
            if (p == ls::PlanCount) {
                out.println("  plans: eu868, us915, eu433");
                return;
            }
            lst::setPlan(p);
        }
        out.printf("  plan %s, %d targets\r\n", ls::planName(lst::plan()), lst::targetCount());
    } else if (strcmp(sub, "clear") == 0) {
        lst::clear();
        out.println("  results cleared");
    } else if (sub[0] == '\0') {
        printStatus(out);
    } else {
        out.println("  lorascan start | stop | plan [eu868 | us915 | eu433] | clear");
    }
}

class LoraScanTool : public Tool {
public:
    const char* id() const override { return "lorascan"; }
    const char* title() const override { return "LoRa Scanner"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    void begin(CommandTable& commands) override {
        if (!c5::available()) return;  // runs on the board that drives the C5
        commands.add({"lorascan", "[start | stop | plan | clear]",
                      "LoRa Scanner: the known networks' frequencies in turn, what is on the air", cmdLorascan,
                      this});
    }
    void loop() override { lst::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::LoraScanTool;
MANTIS_TOOL(LoraScanTool)

#endif  // MANTIS_HAS_DISPLAY
