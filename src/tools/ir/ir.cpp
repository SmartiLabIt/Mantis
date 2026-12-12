// Mantis - tool "ir": infrared remote control. See ir.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "ir.h"

#include <Arduino.h>
#include <SD.h>

#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"

namespace mantis {

namespace ir {

namespace {

int8_t g_rx = hal::kNoPin;
int8_t g_tx = hal::kNoPin;
bool g_begun = false;
uint32_t g_lastActivity = 0;
uint32_t g_bursts = 0;
bool g_lastLevel = true;  // the 38 kHz receiver's OUT idles high, pulses low on an IR mark

constexpr uint32_t kActivityMs = 400;

// Raw capture: the edge interrupt records the microseconds between edges into g_raw; learn() then
// drops the first entry (the idle gap before the signal) into g_cap as the mark/space list.
constexpr int kMaxEdges = 400;
volatile uint32_t g_raw[kMaxEdges];
volatile int g_rawN = 0;
volatile uint32_t g_lastEdge = 0;
volatile bool g_recording = false;
uint16_t g_cap[kMaxEdges];
int g_capN = 0;

void IRAM_ATTR edgeIsr() {
    const uint32_t now = micros();
    if (g_recording && g_rawN < kMaxEdges) g_raw[g_rawN++] = now - g_lastEdge;
    g_lastEdge = now;
}

}  // namespace

void begin() {
    g_rx = static_cast<int8_t>(hal::board().ir.rx);
    g_tx = static_cast<int8_t>(hal::board().ir.tx);
    if (g_rx == hal::kNoPin) return;
    pinMode(g_rx, INPUT_PULLUP);  // the receiver output is push-pull; the pull-up is harmless
    if (g_tx != hal::kNoPin) {
        pinMode(g_tx, OUTPUT);
        digitalWrite(g_tx, LOW);   // emitter LED off until a transmit
    }
    g_begun = true;
    MLOGI("ir", "infrared ready (rx %d, tx %d)", g_rx, g_tx);
}

void poll() {
    if (!g_begun || g_recording) return;         // the ISR owns the pin while learning
    const bool level = digitalRead(g_rx) != 0;   // high = idle, low = an IR mark
    if (g_lastLevel && !level) {                  // falling edge: a new mark
        ++g_bursts;
        g_lastActivity = millis();
    } else if (!level) {
        g_lastActivity = millis();                // still in a mark
    }
    g_lastLevel = level;
}

int learn(uint32_t timeoutMs) {
    if (!g_begun) return 0;
    g_rawN = 0;
    g_lastEdge = micros();
    g_recording = true;
    attachInterrupt(digitalPinToInterrupt(g_rx), edgeIsr, CHANGE);
    const uint32_t start = millis();
    while (g_rawN == 0 && millis() - start < timeoutMs) delay(1);  // wait for the signal to start
    if (g_rawN > 0) {
        // Signal started: wait until a long gap ends the frame (or the buffer fills).
        while (millis() - start < timeoutMs + 400) {
            if (g_rawN >= kMaxEdges - 1) break;
            if (micros() - g_lastEdge > 15000u) break;  // 15 ms of idle = end of the signal
            delay(2);
        }
    }
    g_recording = false;
    detachInterrupt(digitalPinToInterrupt(g_rx));
    int n = g_rawN;
    if (n > kMaxEdges) n = kMaxEdges;
    g_capN = 0;
    for (int i = 1; i < n; ++i) {  // drop [0], the idle gap before the first mark
        uint32_t d = g_raw[i];
        g_cap[g_capN++] = d > 65535u ? 65535u : static_cast<uint16_t>(d);
    }
    MLOGI("ir", "learned %d edges", g_capN);
    return g_capN;
}

int captureLen() { return g_capN; }
const uint16_t* captureData() { return g_cap; }

void setCapture(const uint16_t* durations, int len) {
    if (len > kMaxEdges) len = kMaxEdges;
    for (int i = 0; i < len; ++i) g_cap[i] = durations[i];
    g_capN = len < 0 ? 0 : len;
}

// Write the current capture to an already-built path. The file carries the chosen name, the carrier
// frequency and the raw mark/space list.
bool writeCaptureFile(const char* path, const char* name) {
    File f = SD.open(path, FILE_WRITE);
    if (!f) return false;
    f.printf("Mantis IR\r\nname: %s\r\nfreq: 38000\r\nraw:", name ? name : "");
    for (int i = 0; i < g_capN; ++i) f.printf(" %u", static_cast<unsigned>(g_cap[i]));
    f.print("\r\n");
    f.close();
    MLOGI("ir", "saved %d edges to %s", g_capN, path);
    return true;
}

bool saveCapture(char* path, size_t size) {
    if (g_capN == 0 || !sdcard::mounted()) return false;
    if (!files::newPathIn("ir", "ir", "txt", path, size)) return false;
    return writeCaptureFile(path, "");
}

bool saveCaptureAs(const char* name, char* path, size_t size) {
    if (g_capN == 0 || !sdcard::mounted()) return false;
    // Sanitise the typed name into a filename; an empty name falls back to a time-stamped file.
    char safe[40];
    int k = 0;
    for (const char* p = name; p != nullptr && *p != '\0' && k < static_cast<int>(sizeof(safe)) - 1; ++p) {
        const char c = *p;
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        c == ' ' || c == '-' || c == '_';
        safe[k++] = ok ? c : '_';
    }
    safe[k] = '\0';
    if (k == 0) return saveCapture(path, size);
    SD.mkdir("/mantis");
    SD.mkdir("/mantis/ir");
    snprintf(path, size, "/mantis/ir/%s.txt", safe);
    return writeCaptureFile(path, name);
}

bool loadCapture(const char* path) {
    if (!sdcard::mounted()) return false;
    File f = SD.open(path, FILE_READ);
    if (!f) return false;
    // Find the "raw:" line and parse the space-separated microsecond durations.
    char line[700];
    bool got = false;
    int li = 0;
    while (f.available() && !got) {
        const char c = static_cast<char>(f.read());
        if (c == '\n' || c == '\r') {
            line[li] = '\0';
            if (li > 4 && (line[0] == 'r' || line[0] == 'R') && line[1] == 'a') got = true;  // "raw:"
            else li = 0;
        } else if (li < static_cast<int>(sizeof(line)) - 1) {
            line[li++] = c;
        } else {
            li = 0;  // over-long line: skip it
        }
    }
    f.close();
    if (!got) return false;
    const char* p = line + 3;  // past "raw"
    g_capN = 0;
    while (*p != '\0' && g_capN < kMaxEdges) {
        while (*p == ' ' || *p == ':' ) ++p;
        if (*p < '0' || *p > '9') { if (*p) ++p; continue; }
        unsigned v = 0;
        while (*p >= '0' && *p <= '9') v = v * 10 + static_cast<unsigned>(*p++ - '0');
        g_cap[g_capN++] = v > 65535u ? 65535u : static_cast<uint16_t>(v);
    }
    MLOGI("ir", "loaded %d edges from %s", g_capN, path);
    return g_capN > 0;
}

bool transmit() {
    if (!g_begun || g_tx == hal::kNoPin || g_capN == 0) return false;
    ledcAttach(g_tx, 38000, 8);          // 38 kHz carrier, 8-bit duty
    for (int i = 0; i < g_capN; ++i) {
        ledcWrite(g_tx, (i % 2) == 0 ? 128 : 0);  // even = mark (carrier on), odd = space (off)
        const uint32_t t0 = micros();
        while (micros() - t0 < g_cap[i]) { /* hold this mark/space */ }
    }
    ledcWrite(g_tx, 0);
    ledcDetach(g_tx);
    MLOGI("ir", "replayed %d edges", g_capN);
    return true;
}

bool begun() { return g_begun; }
bool activity() { return g_begun && (millis() - g_lastActivity) < kActivityMs; }
uint32_t bursts() { return g_bursts; }
int8_t rxPin() { return g_rx; }
int8_t txPin() { return g_tx; }

}  // namespace ir

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdIr(int argc, const char* const argv[], Output& out, void*) {
    if (!ir::begun()) {
        out.println("  no IR pins on this board profile");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "learn")) {
        out.println("  point a remote at the receiver and press a button (4 s)...");
        const int n = ir::learn(4000);
        if (n > 0) out.printf("  captured %d edges\r\n", n);
        else out.println("  nothing captured");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "send")) {
        if (ir::captureLen() == 0) out.println("  nothing to send - 'ir learn' first");
        else out.printf("  %s\r\n", ir::transmit() ? "sent" : "send failed");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "mock")) {  // a fake signal, to test save/replay with no RX
        static const uint16_t f[] = {9000, 4500, 560, 560, 560, 1690, 560, 560, 560, 1690, 560, 39000};
        ir::setCapture(f, 12);
        out.println("  mock signal set (12 edges)");
        return;
    }
    out.printf("  IR receiver on GPIO %d, emitter on GPIO %d\r\n", ir::rxPin(), ir::txPin());
    out.printf("  %s, %lu marks seen, last capture %d edges\r\n", ir::activity() ? "signal NOW" : "idle",
               static_cast<unsigned long>(ir::bursts()), ir::captureLen());
    out.println("  'ir learn' to capture a button, 'ir send' to replay it");
}

class IrTool : public Tool {
public:
    const char* id() const override { return "ir"; }
    const char* title() const override { return "Infrared"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapInfrared; }

    void begin(CommandTable& commands) override {
        ir::begin();
        commands.add({"ir", "[learn | send | mock]", "Infrared remote: learn a button and replay it", cmdIr, this});
    }
    void loop() override { ir::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::IrTool;
MANTIS_TOOL(IrTool)
