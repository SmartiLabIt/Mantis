// Mantis - tool "loraband": the LoRa Waterfall. See loraband.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "loraband.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <new>

#include "core/clock.h"
#include "core/files.h"
#include "core/keepawake.h"
#include "core/log.h"
#include "core/tool.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "mantis_lora_scan.h"
#include "tools/gps/gps.h"
#include "tools/link/link.h"

namespace mantis {

namespace lorabandtool {

namespace {

namespace lb = ::mantis::loraband;

constexpr uint32_t kSettleMs = 300;    // a row sent before the C5 was retuned is left out
constexpr uint32_t kRestartMs = 3500;  // no row for this long: start the sweep again
constexpr uint32_t kFlushMs = 5000;

// The rows, in PSRAM (the S3's internal RAM is kept for the rest): made on first use.
struct Big {
    int8_t rows[kRows][lb::kBins];
    int8_t hold[lb::kBins];
    uint16_t hits[lb::kBins];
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

uint8_t g_plan = lorascan::PlanEu868;
bool g_loaded = false;
lb::Span g_full, g_span;
lb::Grid g_grid;
bool g_running = false;
uint32_t g_startMs = 0, g_lastRowMs = 0;
int g_head = 0, g_count = 0;
uint32_t g_rows = 0;
uint8_t g_sweeps = 0;
int g_floor = lb::kNone;
uint32_t g_changes = 0;

File g_file;
bool g_rec = false;
char g_path[64] = "";
uint32_t g_recRows = 0, g_lastFlushMs = 0;

void resetRows() {
    g_head = g_count = 0;
    g_rows = 0;
    g_sweeps = 0;
    g_floor = lb::kNone;
    for (int8_t& v : B().hold) v = lb::kNone;
    for (uint16_t& v : B().hits) v = 0;
    ++g_changes;
}

void load() {
    if (g_loaded) return;
    g_loaded = true;
    Preferences p;
    if (p.begin("loraband", false)) {  // read-write: creates the namespace, no error the first time
        g_plan = p.getUChar("plan", lorascan::PlanEu868);
        p.end();
    }
    if (g_plan >= lorascan::PlanCount) g_plan = lorascan::PlanEu868;
    g_full = g_span = lb::planSpan(g_plan);
    g_grid = lb::gridFor(g_span);
}

void sweep() {  // (re)start the C5 on the current span
    c5::loraBandStart(g_grid.firstHz, g_grid.stepHz, static_cast<uint8_t>(g_grid.n), g_grid.bwCode, kRowMs);
    g_startMs = millis();
}

// UTC as 2026-12-23T18:31:05Z: from the GPS when it has the date and time, else from the clock if it is set,
// else empty.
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

void writeRow(const int8_t* r) {
    char line[48];
    char utc[24];
    utcNow(utc, sizeof(utc));
    snprintf(line, sizeof(line), "%s,%lu,%u", utc, static_cast<unsigned long>(millis() - g_startMs), g_sweeps);
    g_file.print(line);
    for (int i = 0; i < g_grid.n; ++i) {
        if (r[i] == lb::kNone) g_file.print(",");
        else {
            snprintf(line, sizeof(line), ",%d", r[i]);
            g_file.print(line);
        }
    }
    g_file.print("\r\n");
    ++g_recRows;
}

void onRow(const int8_t* dbm, uint8_t n, uint8_t sweeps) {
    if (!g_running || n != g_grid.n || millis() - g_startMs < kSettleMs) return;  // not this span's
    Big& b = B();
    int8_t* r = b.rows[g_head];
    memcpy(r, dbm, static_cast<size_t>(n));
    g_head = (g_head + 1) % kRows;
    if (g_count < kRows) ++g_count;
    ++g_rows;
    g_sweeps = sweeps;
    g_lastRowMs = millis();
    const int f = lb::floorOf(r, n);
    if (f != lb::kNone) g_floor = g_floor == lb::kNone ? f : (3 * g_floor + f) / 4;  // smoothed
    for (int i = 0; i < n; ++i) {
        if (r[i] == lb::kNone) continue;
        if (r[i] > b.hold[i]) b.hold[i] = r[i];
        if (g_floor != lb::kNone && r[i] >= g_floor + kHotDb && b.hits[i] < 0xFFFF) ++b.hits[i];
    }
    if (g_rec) writeRow(r);
    ++g_changes;
}

void changeSpan(const lb::Span& s) {
    if (g_rec) stopRec();  // one file, one grid
    g_span = s;
    g_grid = lb::gridFor(g_span);
    resetRows();
    if (g_running) sweep();
}

}  // namespace

void start() {
    load();
    if (!c5::available() || g_running) return;
    c5::setLoraBandSink(&onRow);
    g_running = true;
    resetRows();
    sweep();
}

void stop() {
    if (!g_running) return;
    stopRec();
    g_running = false;
    c5::setLoraBandSink(nullptr);
    c5::loraStop();
    ++g_changes;
}

void poll() {
    if (!g_running) return;
    const uint32_t now = millis();
    const uint32_t last = g_rows ? g_lastRowMs : g_startMs;
    if (now - last > kRestartMs) sweep();  // the start was missed, or the C5 restarted
    if (g_rec && now - g_lastFlushMs >= kFlushMs) {
        g_lastFlushMs = now;
        g_file.flush();
    }
}

bool running() { return g_running; }
bool radioUp() { return g_running && g_rows > 0 && millis() - g_lastRowMs < 3000; }

uint8_t plan() {
    load();
    return g_plan;
}

void setPlan(uint8_t p) {
    load();
    if (p >= lorascan::PlanCount) return;
    g_plan = p;
    Preferences prefs;
    if (prefs.begin("loraband", false)) {
        prefs.putUChar("plan", p);
        prefs.end();
    }
    g_full = lb::planSpan(p);
    changeSpan(g_full);
}

const lb::Span& span() {
    load();
    return g_span;
}
const lb::Span& fullSpan() {
    load();
    return g_full;
}
const lb::Grid& grid() {
    load();
    return g_grid;
}
bool zoomed() {
    load();
    return g_span.startHz != g_full.startHz || g_span.endHz != g_full.endHz;
}
bool canZoomIn() {
    load();
    return lb::canZoomIn(g_span);
}
void zoomIn(uint32_t centerHz) {
    load();
    if (lb::canZoomIn(g_span)) changeSpan(lb::zoomIn(g_span, g_full, centerHz));
}
void zoomOut() {
    load();
    if (zoomed()) changeSpan(g_full);
}

int rowCount() { return g_count; }
const int8_t* row(int age) {
    if (age < 0) age = 0;
    if (age >= g_count) age = g_count ? g_count - 1 : 0;
    return B().rows[(g_head - 1 - age + 2 * kRows) % kRows];
}
const int8_t* maxHold() { return B().hold; }
int floorDbm() { return g_floor; }
uint32_t rows() { return g_rows; }
uint8_t lastSweeps() { return g_sweeps; }
uint16_t hits(int bin) { return (bin >= 0 && bin < lb::kBins) ? B().hits[bin] : 0; }
int peaks(lb::Peak* out, int cap) {
    if (g_floor == lb::kNone) return 0;
    return lb::peaks(B().hold, g_grid.n, g_floor + kHotDb, out, cap);
}

bool recording() { return g_rec; }

bool startRec() {
    load();
    if (g_rec) return true;
    if (!sdcard::mount()) {
        MLOGW("loraband", "no SD card: cannot record");
        return false;
    }
    if (!files::newPathIn("lora", "band", "csv", g_path, sizeof(g_path))) {
        g_path[0] = '\0';
        return false;
    }
    g_file = SD.open(g_path, FILE_WRITE);
    if (!g_file) {
        MLOGW("loraband", "could not open %s", g_path);
        g_path[0] = '\0';
        return false;
    }
    // The header: the time, the ms since the sweep started, the sweeps in the row, then each bin's centre.
    g_file.print("utc,ms,sweeps");
    char f[16];
    for (int i = 0; i < g_grid.n; ++i) {
        snprintf(f, sizeof(f), ",%.4f", lb::binHz(g_grid, i) / 1e6);
        g_file.print(f);
    }
    g_file.print("\r\n");
    g_file.flush();
    g_recRows = 0;
    g_lastFlushMs = millis();
    g_rec = true;
    keepawake::hold(&g_rec);  // a recording left on its own must not stand the device by
    MLOGI("loraband", "recording to %s", g_path);
    ++g_changes;
    return true;
}

void stopRec() {
    if (!g_rec) return;
    g_rec = false;
    keepawake::release(&g_rec);
    g_file.flush();
    g_file.close();
    MLOGI("loraband", "saved %lu rows in %s", static_cast<unsigned long>(g_recRows), g_path);
    ++g_changes;
}

const char* recPath() { return g_path; }
uint32_t recRows() { return g_recRows; }

void clear() {
    load();
    resetRows();
}

uint32_t changes() { return g_changes; }

}  // namespace lorabandtool

namespace {

namespace lbt = ::mantis::lorabandtool;
namespace lb = ::mantis::loraband;

const char* const kUsage =
    "  loraband start | stop | plan [eu868 | us915 | eu433] | zoom <MHz> | full | rec | stop rec | clear";

void printStatus(Output& out) {
    const lb::Span& s = lbt::span();
    const lb::Grid& g = lbt::grid();
    out.printf("  %s%s: %.3f-%.3f MHz, %d bins of %.1f kHz (receiver %.2f kHz): %s, %lu rows, %u sweeps a row\r\n",
               lorascan::planName(lbt::plan()), lbt::zoomed() ? " (zoomed)" : "", s.startHz / 1e6, s.endHz / 1e6,
               g.n, g.stepHz / 1000.0, g.bwHz / 1000.0, lbt::running() ? "sweeping" : "stopped",
               static_cast<unsigned long>(lbt::rows()), lbt::lastSweeps());
    if (lbt::floorDbm() != lb::kNone) out.printf("  noise floor %d dBm\r\n", lbt::floorDbm());
    if (lbt::recording())
        out.printf("  recording to %s, %lu rows\r\n", lbt::recPath(), static_cast<unsigned long>(lbt::recRows()));
    lb::Peak p[8];
    const int n = lbt::peaks(p, 8);
    for (int i = 0; i < n; ++i)
        out.printf("   %.4f MHz  max %d dBm, %d bin%s wide, busy in %u of %lu rows\r\n", lb::binHz(g, p[i].bin) / 1e6,
                   p[i].dbm, p[i].width, p[i].width == 1 ? "" : "s", lbt::hits(p[i].bin),
                   static_cast<unsigned long>(lbt::rows()));
    if (n == 0 && lbt::rows() > 0) out.println("   nothing 10 dB over the floor yet");
    out.println(kUsage);
}

void cmdLoraband(int argc, const char* const argv[], Output& out, void*) {
    const char* sub = argc > 1 ? argv[1] : "";
    if (strcmp(sub, "start") == 0) {
        lbt::start();
        out.println(lbt::running() ? "  sweeping" : "  the C5 is not connected");
    } else if (strcmp(sub, "stop") == 0 && argc > 2 && strcmp(argv[2], "rec") == 0) {
        lbt::stopRec();
        out.println("  recording stopped");
    } else if (strcmp(sub, "stop") == 0) {
        lbt::stop();
        out.println("  stopped");
    } else if (strcmp(sub, "plan") == 0) {
        if (argc > 2) {
            uint8_t p = lorascan::PlanCount;
            if (equalsIgnoreCase(argv[2], "eu868")) p = lorascan::PlanEu868;
            else if (equalsIgnoreCase(argv[2], "us915")) p = lorascan::PlanUs915;
            else if (equalsIgnoreCase(argv[2], "eu433")) p = lorascan::PlanEu433;
            if (p == lorascan::PlanCount) {
                out.println("  plans: eu868, us915, eu433");
                return;
            }
            lbt::setPlan(p);
        }
        printStatus(out);
    } else if (strcmp(sub, "zoom") == 0 && argc > 2) {
        lbt::zoomIn(static_cast<uint32_t>(atof(argv[2]) * 1e6 + 0.5));
        printStatus(out);
    } else if (strcmp(sub, "full") == 0) {
        lbt::zoomOut();
        printStatus(out);
    } else if (strcmp(sub, "rec") == 0) {
        out.println(lbt::startRec() ? "  recording" : "  no SD card");
    } else if (strcmp(sub, "clear") == 0) {
        lbt::clear();
        out.println("  cleared");
    } else if (sub[0] == '\0') {
        printStatus(out);
    } else {
        out.println(kUsage);
    }
}

class LoraBandTool : public Tool {
public:
    const char* id() const override { return "loraband"; }
    const char* title() const override { return "LoRa Waterfall"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapLora; }
    void begin(CommandTable& commands) override {
        if (!c5::available()) return;  // runs on the board that drives the C5
        commands.add({"loraband", "[start | stop | plan | zoom | full | rec | clear]",
                      "LoRa Waterfall: the RSSI across the band, a row a second; where something transmits",
                      cmdLoraband, this});
    }
    void loop() override { lbt::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::LoraBandTool;
MANTIS_TOOL(LoraBandTool)

#endif  // MANTIS_HAS_DISPLAY
