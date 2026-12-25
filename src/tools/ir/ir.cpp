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

// ---- universal power-off (a small TV-B-Gone-style code table) -----------------------------------
// Each entry is a well-known TV "power" command; the encoders below turn it into a mark/space list
// that the emitter sends. The table is easy to extend - add a row with the protocol, the code and the
// carrier. Sweeping the whole table makes most TVs in range switch off.
enum Proto : uint8_t { PNec, PSamsung, PSony, PRc5 };
struct PowerCode {
    uint8_t proto;
    uint32_t data;
    uint8_t bits;
    uint16_t hz;
};
const PowerCode kPower[] = {
    {PSamsung, 0xE0E040BF, 32, 38000},  // Samsung
    {PNec, 0x20DF10EF, 32, 38000},      // LG
    {PNec, 0x02FD48B7, 32, 38000},      // Toshiba / common NEC sets
    {PSony, 0xA90, 12, 40000},          // Sony (SIRC 12-bit)
    {PRc5, 0x300C, 14, 36000},          // Philips (RC5 power, command 12)
    {PRc5, 0x380C, 14, 36000},          // Philips (RC5 power, other toggle state)
};
volatile int g_sweep = 0;  // codes sent so far in a running sweep (for the on-screen read-out)

// NEC / Samsung: a leading header, then the bits MSB-first (each a 560 us mark, then a 1690 us space
// for a 1 or a 560 us space for a 0), and a final stop mark. Samsung differs only in its 4500/4500 us
// header (NEC uses 9000/4500).
int encodeNec(uint16_t* out, uint32_t data, int bits, bool samsung) {
    int n = 0;
    out[n++] = samsung ? 4500 : 9000;
    out[n++] = 4500;
    for (int i = bits - 1; i >= 0; --i) {
        out[n++] = 560;
        out[n++] = ((data >> i) & 1u) ? 1690 : 560;
    }
    out[n++] = 560;
    return n;
}

// Sony SIRC: a 2400 us header mark and a 600 us space, then the bits MSB-first (a 1200 us mark for a 1
// or a 600 us mark for a 0), each followed by a 600 us space. Sent at 40 kHz.
int encodeSony(uint16_t* out, uint32_t data, int bits) {
    int n = 0;
    out[n++] = 2400;
    out[n++] = 600;
    for (int i = bits - 1; i >= 0; --i) {
        out[n++] = ((data >> i) & 1u) ? 1200 : 600;
        out[n++] = 600;
    }
    return n;
}

// Philips RC5: 14 Manchester bits at 889 us a half-bit, MSB-first. A 1 is a space then a mark, a 0 a
// mark then a space. Build the half-bit levels, then run-length-encode them so the list starts on the
// first mark (as the transmitter expects) and merges adjacent equal half-bits. Sent at 36 kHz.
int encodeRc5(uint16_t* out, uint32_t data, int bits) {
    constexpr uint16_t kHalf = 889;
    bool lvl[64];
    int h = 0;
    for (int i = bits - 1; i >= 0; --i) {
        const bool one = (data >> i) & 1u;
        lvl[h++] = !one;  // first half-bit: off for a 1, on for a 0
        lvl[h++] = one;   // second half-bit: on for a 1, off for a 0
    }
    int n = 0;
    int i = 0;
    while (i < h && !lvl[i]) ++i;  // drop the idle before the first mark
    while (i < h) {
        const bool cur = lvl[i];
        int run = 0;
        while (i < h && lvl[i] == cur) {
            ++run;
            ++i;
        }
        out[n++] = static_cast<uint16_t>(run * kHalf);  // out[0] is a mark (cur == on) by construction
    }
    return n;
}

int encodePower(const PowerCode& c, uint16_t* out) {
    switch (c.proto) {
        case PSamsung: return encodeNec(out, c.data, c.bits, true);
        case PNec: return encodeNec(out, c.data, c.bits, false);
        case PSony: return encodeSony(out, c.data, c.bits);
        case PRc5: return encodeRc5(out, c.data, c.bits);
    }
    return 0;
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

bool receiverResponds() {
    if (!g_begun) return false;
    if (g_recording) return true;  // learning: the ISR owns the pin
    bool high = false;
    // A few tries over about 5 ms: during an IR mark the receiver itself holds the line low.
    for (int i = 0; i < 8 && !high; ++i) {
        pinMode(g_rx, OUTPUT);
        digitalWrite(g_rx, LOW);
        delayMicroseconds(5);
        pinMode(g_rx, INPUT);    // no pull: only the receiver's own pull-up can raise it
        delayMicroseconds(30);   // tens of kilohms and a few picofarads: back high in a few microseconds
        high = digitalRead(g_rx) != 0;
        if (!high) delayMicroseconds(600);
    }
    pinMode(g_rx, INPUT_PULLUP);
    return high;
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

void clearCapture() { g_capN = 0; }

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
    // Scan for the "raw:" line, then parse its space-separated microsecond values straight from the
    // stream - no whole-line buffer, so a long capture (e.g. an air-conditioner remote) cannot overflow
    // one and be dropped.
    g_capN = 0;
    bool lineStart = true, inRaw = false, inNum = false;
    int pfx = 0;  // how many of "raw" have matched at the current line start
    unsigned v = 0;
    while (f.available()) {
        const char c = static_cast<char>(f.read());
        if (c == '\n' || c == '\r') {  // end of a line
            if (inRaw) break;          // the raw line's numbers are all read
            lineStart = true;
            pfx = 0;
            continue;
        }
        if (!inRaw) {
            if (lineStart) {
                const char want[3] = {'r', 'a', 'w'};
                if (pfx < 3 && (c == want[pfx] || (pfx == 0 && c == 'R'))) {
                    if (++pfx == 3) inRaw = true;  // matched "raw"; the numbers follow on this line
                } else {
                    lineStart = false;  // not the raw line; wait for the next newline
                }
            }
            continue;
        }
        if (c >= '0' && c <= '9') {  // inside the raw line: collect each number
            v = v * 10 + static_cast<unsigned>(c - '0');
            inNum = true;
        } else if (inNum) {
            if (g_capN < kMaxEdges) g_cap[g_capN++] = v > 65535u ? 65535u : static_cast<uint16_t>(v);
            v = 0;
            inNum = false;
        }
    }
    if (inNum && g_capN < kMaxEdges) g_cap[g_capN++] = v > 65535u ? 65535u : static_cast<uint16_t>(v);
    f.close();
    MLOGI("ir", "loaded %d edges from %s", g_capN, path);
    return g_capN > 0;
}

// Transmit through the RMT peripheral, not LEDC. RMT is the ESP32's dedicated IR transmitter: it emits
// the whole mark/space list with a hardware-generated carrier, so a mid-frame task switch cannot break
// the timing, and it does not share the LEDC blocks the display backlight (LovyanGFX Light_PWM) holds -
// sharing LEDC with the backlight is what left only the first replay working.
bool g_rmtReady = false;
uint32_t g_rmtHz = 0;

static bool rmtEnsure(uint32_t hz) {
    if (!g_rmtReady) {
        const bool ok = rmtInit(g_tx, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 1000000);  // 1 MHz => 1 us/tick
        MLOGI("ir", "rmtInit(gpio %d) = %d", g_tx, ok ? 1 : 0);
        if (!ok) return false;
        g_rmtReady = true;
        g_rmtHz = 0;
    }
    if (hz != g_rmtHz) {
        // The carrier on the marks (the symbols' high level), 1/3 duty. The core's carrier_level goes
        // straight into the driver's polarity_active_low, so false is what puts the carrier on the high
        // level (true put it on the spaces, with the LED steadily on during the marks: a signal no
        // receiver reads). The duty is a fraction, 0-1 (33 was taken as out of range, so 50 %).
        rmtSetCarrier(g_tx, true, false, hz, 0.33f);
        g_rmtHz = hz;
    }
    return true;
}

void txReset() { g_rmtReady = false; }  // re-init RMT after a manual steady-drive diagnostic

// Send a raw mark/space list (microseconds) modulated at a given carrier: even indices are marks
// (carrier on), odd indices are spaces (off). Blocks for the length of the signal.
static void transmitRaw(const uint16_t* d, int n, uint32_t hz) {
    if (g_tx == hal::kNoPin || n <= 0) return;
    if (!rmtEnsure(hz)) return;
    static rmt_data_t sym[kMaxEdges / 2 + 2];
    int s = 0;
    for (int i = 0; i < n && s < static_cast<int>(sizeof(sym) / sizeof(sym[0])); i += 2) {
        uint32_t mark = d[i];
        uint32_t space = (i + 1 < n) ? d[i + 1] : 1u;  // a trailing lone mark gets a 1 us tail
        if (mark > 32767u) mark = 32767u;              // an RMT duration is 15-bit (<= 32767 ticks)
        if (space > 32767u) space = 32767u;
        sym[s].duration0 = mark;
        sym[s].level0 = 1;  // mark: carrier on
        sym[s].duration1 = space;
        sym[s].level1 = 0;  // space: off
        ++s;
    }
    rmtWrite(g_tx, sym, s, 1000);  // blocking, up to 1 s (our frames are tens of ms)
}

// Replay the current capture several times at a chosen carrier. A real remote press sends the frame
// 3-5 times (the user counted the flashes), and many devices ignore a single frame.
void replayAt(uint32_t hz) {
    constexpr int kRepeats = 5;
    for (int rep = 0; rep < kRepeats; ++rep) {
        transmitRaw(g_cap, g_capN, hz);
        if (rep < kRepeats - 1) delay(45);  // inter-frame gap, as between a remote's repeats
    }
}

bool transmit() {
    if (!g_begun || g_tx == hal::kNoPin || g_capN == 0) return false;
    replayAt(38000);  // learned/loaded signals are captured at 38 kHz
    MLOGI("ir", "replayed %d edges x5", g_capN);
    return true;
}

bool transmitAt(uint32_t hz) {  // replay at a given carrier, to find a non-38 kHz device's frequency
    if (!g_begun || g_tx == hal::kNoPin || g_capN == 0) return false;
    replayAt(hz);
    MLOGI("ir", "replayed %d edges x5 at %u Hz", g_capN, static_cast<unsigned>(hz));
    return true;
}

// Self-test of the carrier: replay the capture while the on-board 38 kHz receiver watches. The receiver
// demodulates only ~38 kHz, so if it counts edges during the transmit, a real carrier is leaving the
// emitter (point the emitter at the receiver). Zero edges with the emitter aimed at it = the carrier is
// not being generated (the LED is on steadily during marks, which no demodulating receiver reacts to).
// The receiver's edges are timed, like a learn (g_raw), so the console can show what came back beside
// what was sent: counting alone cannot tell a signal sent upside down (the carrier on the spaces).
uint32_t loopbackTest() {
    if (!g_begun || g_rx == hal::kNoPin || g_capN == 0) return 0;
    g_rawN = 0;
    g_lastEdge = micros();
    g_recording = true;
    attachInterrupt(digitalPinToInterrupt(g_rx), edgeIsr, CHANGE);
    transmit();
    delay(60);
    detachInterrupt(digitalPinToInterrupt(g_rx));
    g_recording = false;
    return static_cast<uint32_t>(g_rawN);
}

int powerOffSweep() {
    if (!g_begun || g_tx == hal::kNoPin) return 0;
    const int total = static_cast<int>(sizeof(kPower) / sizeof(kPower[0]));
    uint16_t buf[200];
    g_sweep = 0;
    for (int c = 0; c < total; ++c) {
        const int n = encodePower(kPower[c], buf);
        for (int rep = 0; rep < 2 && n > 0; ++rep) {  // send twice, as a real remote press repeats
            transmitRaw(buf, n, kPower[c].hz);
            delay(40);
        }
        g_sweep = c + 1;
        delay(120);  // let each set act on its code before the next
    }
    MLOGI("ir", "power-off sweep: %d codes", total);
    return total;
}

int powerOffCodes() { return static_cast<int>(sizeof(kPower) / sizeof(kPower[0])); }
int powerOffProgress() { return g_sweep; }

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
    if (argc >= 2 && equalsIgnoreCase(argv[1], "off")) {  // universal power-off sweep
        out.printf("  sweeping %d power codes...\r\n", ir::powerOffCodes());
        const int n = ir::powerOffSweep();
        out.printf("  sent %d codes\r\n", n);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "hi")) {  // drive the emitter steadily on (camera check)
        const int pin = ir::txPin();
        pinMode(pin, OUTPUT);
        digitalWrite(pin, HIGH);
        ir::txReset();  // the next 'ir send' must re-init RMT after this manual drive
        out.printf("  TX (GPIO %d) held HIGH - LED should glow steadily on a phone camera\r\n", pin);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "lo")) {  // emitter off
        const int pin = ir::txPin();
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
        ir::txReset();
        out.printf("  TX (GPIO %d) held LOW\r\n", pin);
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "dump")) {  // print the raw capture, to check save/load
        const int n = ir::captureLen();
        const uint16_t* d = ir::captureData();
        out.printf("  %d edges:", n);
        for (int i = 0; i < n; ++i) out.printf(" %u", static_cast<unsigned>(d[i]));
        out.println("");
        return;
    }
    if (argc >= 3 && equalsIgnoreCase(argv[1], "sendf")) {  // replay at a chosen carrier (find the Hz)
        if (ir::captureLen() == 0) { out.println("  nothing to send - learn or load first"); return; }
        const uint32_t hz = static_cast<uint32_t>(atoi(argv[2]));
        if (hz < 20000 || hz > 60000) { out.println("  give a carrier 20000-60000 (e.g. 36000)"); return; }
        out.printf("  sending at %u Hz (x5)...\r\n", static_cast<unsigned>(hz));
        out.printf("  %s\r\n", ir::transmitAt(hz) ? "sent" : "send failed");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "loop")) {  // carrier self-test via the on-board receiver
        if (ir::captureLen() == 0) { out.println("  nothing loaded - 'ir mock' or 'ir learn' first"); return; }
        out.println("  aim the emitter at the receiver; transmitting...");
        const uint32_t n = ir::loopbackTest();
        out.printf("  receiver saw %lu edges during TX  (0 with emitter aimed = NO 38 kHz carrier)\r\n",
                   static_cast<unsigned long>(n));
        // What was sent (one frame; transmit() repeats it five times) and every edge that came back, marks
        // and spaces in microseconds. [0] of the received list is the idle time before the first mark,
        // so it is left out.
        out.print("  sent (x5):");
        for (int i = 0; i < ir::captureLen(); ++i) out.printf(" %u", static_cast<unsigned>(ir::captureData()[i]));
        out.print("\r\n  received:");
        for (int i = 1; i < static_cast<int>(n); ++i) out.printf(" %lu", static_cast<unsigned long>(ir::g_raw[i]));
        out.println("");
        return;
    }
    if (argc >= 3 && equalsIgnoreCase(argv[1], "save")) {  // save the capture to SD (diagnoses save path)
        if (ir::captureLen() == 0) { out.println("  nothing to save - 'ir learn' or 'ir mock' first"); return; }
        if (!sdcard::mounted()) { out.println("  no SD mounted - 'sd mount' first"); return; }
        char path[64];
        if (ir::saveCaptureAs(argv[2], path, sizeof(path))) out.printf("  saved to %s\r\n", path);
        else out.println("  save FAILED (SD write error)");
        return;
    }
    out.printf("  IR receiver on GPIO %d, emitter on GPIO %d\r\n", ir::rxPin(), ir::txPin());
    out.printf("  %s, %lu marks seen, last capture %d edges\r\n", ir::activity() ? "signal NOW" : "idle",
               static_cast<unsigned long>(ir::bursts()), ir::captureLen());
    out.printf("  'ir learn' to capture a button, 'ir send' to replay it, 'ir off' for the power sweep (%d codes)\r\n",
               ir::powerOffCodes());
}

class IrTool : public Tool {
public:
    const char* id() const override { return "ir"; }
    const char* title() const override { return "Infrared"; }
    ToolCategory category() const override { return ToolCategory::Radio; }
    uint32_t requiredCaps() const override { return hal::CapInfrared; }

    void begin(CommandTable& commands) override {
        ir::begin();
        commands.add({"ir", "[learn | send | off | mock]",
                       "Infrared remote: learn/replay a button, or a universal power-off sweep", cmdIr, this});
    }
    void loop() override { ir::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::IrTool;
MANTIS_TOOL(IrTool)
