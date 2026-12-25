// Mantis - tool "blescan": Bluetooth LE scanner and tracker detection, passive.
// Command: ble. Guide: docs/tools/blescan.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "blescan.h"

#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <SD.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/psram.h"
#include "core/clock.h"
#include "core/files.h"
#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"

namespace mantis {

namespace blescan {

namespace {

constexpr uint32_t kWindowS = 10;    // the scan restarts every 10 s: the library forgets old devices
constexpr int kQueueLength = 48;
constexpr int kPerPoll = 24;         // advertisements handled at each turn of the main loop

// What the radio task hands to the main loop.
struct RawAdv {
    uint8_t addr[6];
    uint8_t addrType;
    int8_t rssi;
    uint8_t len;
    uint8_t data[62];
};

PsramArray<Device, kMaxDevices> g_devs;  // in PSRAM (core/psram.h)
int g_order[kMaxDevices];
int g_count = 0;
bool g_running = false;
bool g_inited = false;
bool g_sortDue = false;
uint32_t g_lastSort = 0;
std::atomic<uint32_t> g_dropped {0};   // written by the Bluetooth task
std::atomic<uint32_t> g_received {0};
uint32_t g_windows = 0;
uint32_t g_startFailures = 0;
uint32_t g_lastWindow = 0;
QueueHandle_t g_queue = nullptr;
RawObserver g_observer = nullptr;
BLEScan* g_scan = nullptr;

// ---- what an advertisement says ---------------------------------------------------------------

const char* companyName(uint16_t id) {
    switch (id) {
        case 0x0002: return "Intel";
        case 0x0006: return "Microsoft";
        case 0x000A: return "Qualcomm";
        case 0x000F: return "Broadcom";
        case 0x004C: return "Apple";
        case 0x0059: return "Nordic Semiconductor";
        case 0x005D: return "Realtek";
        case 0x0075: return "Samsung";
        case 0x0087: return "Garmin";
        case 0x009E: return "Bose";
        case 0x00C4: return "LG Electronics";
        case 0x00E0: return "Google";
        case 0x012D: return "Sony";
        case 0x0171: return "Amazon";
        case 0x027D: return "Huawei";
        case 0x02E5: return "Espressif";
        case 0x038F: return "Xiaomi";
        default: return "";
    }
}

struct Parsed {
    char name[24];
    uint16_t company = 0xFFFF;
    int8_t txPower = -128;
    const char* vendor = "";
    const char* kind = "";
    const char* tracker = nullptr;
    bool separated = false;
    uint16_t services[4] = {};
    uint8_t serviceCount = 0;
};

void addService(Parsed& p, uint16_t uuid) {
    for (uint8_t i = 0; i < p.serviceCount; ++i) {
        if (p.services[i] == uuid) return;
    }
    if (p.serviceCount < sizeof(p.services) / sizeof(p.services[0])) p.services[p.serviceCount++] = uuid;
}

void classifyService(uint16_t uuid, const uint8_t* data, uint8_t len, Parsed& p) {
    addService(p, uuid);
    switch (uuid) {
        case 0xFD5A:
            p.tracker = "Samsung SmartTag";
            p.vendor = "Samsung";
            break;
        case 0xFEED: case 0xFEEC:
            p.tracker = "Tile";
            p.vendor = "Tile";
            break;
        case 0xFE33:
            p.tracker = "Chipolo";
            p.vendor = "Chipolo";
            break;
        case 0xFEAA:  // Eddystone frames; 0x40 and 0x41 are Google's Find My Device network
            if (len >= 1 && (data[0] == 0x40 || data[0] == 0x41)) {
                p.tracker = "Google Find My";
                p.vendor = "Google";
                p.separated = data[0] == 0x41;  // unwanted-tracking protection mode
            } else if (!p.tracker) {
                p.kind = "Eddystone beacon";
            }
            break;
        case 0xFE2C:
            if (!p.tracker) p.kind = "Google Fast Pair";
            if (!p.vendor[0]) p.vendor = "Google";
            break;
        case 0xFE95:
            if (!p.vendor[0]) p.vendor = "Xiaomi";
            break;
        case 0xFEF3: case 0xFE9F:  // services of Google, common on Android phones
            if (!p.vendor[0]) p.vendor = "Google";
            break;
        default:
            break;
    }
}

void classifyApple(const uint8_t* v, uint8_t len, Parsed& p) {
    if (len < 3) return;
    switch (v[2]) {  // type of the Apple message, after the company identifier
        case 0x12:   // Find My network ("offline finding")
            p.tracker = "Apple Find My";
            p.separated = len >= 4 && v[3] == 0x19;  // the long form: away from its owner
            break;
        case 0x07: p.kind = "AirPods / Beats"; break;
        case 0x02: p.kind = "iBeacon"; break;
        case 0x09: p.kind = "AirPlay"; break;
        case 0x0C: p.kind = "Handoff"; break;
        case 0x0F: p.kind = "Nearby action"; break;
        case 0x10: p.kind = "Apple device"; break;
        default: break;
    }
}

void parse(const uint8_t* d, uint8_t len, Parsed& p) {
    p.name[0] = '\0';
    for (uint8_t i = 0; i + 1 < len;) {
        const uint8_t l = d[i];
        if (l == 0 || i + 1 + l > len) break;
        const uint8_t type = d[i + 1];
        const uint8_t* v = d + i + 2;
        const uint8_t vlen = static_cast<uint8_t>(l - 1);
        switch (type) {
            case 0x08: case 0x09: {  // shortened or complete local name
                const uint8_t n = vlen < sizeof(p.name) - 1 ? vlen : sizeof(p.name) - 1;
                memcpy(p.name, v, n);
                p.name[n] = '\0';
                for (uint8_t k = 0; k < n; ++k) {
                    if (p.name[k] < 0x20) p.name[k] = '?';
                }
                break;
            }
            case 0x0A:
                if (vlen >= 1) p.txPower = static_cast<int8_t>(v[0]);
                break;
            case 0xFF:  // manufacturer data: company identifier first
                if (vlen >= 2) {
                    p.company = static_cast<uint16_t>(v[0] | (v[1] << 8));
                    const char* c = companyName(p.company);
                    if (c[0] && !p.vendor[0]) p.vendor = c;
                    if (p.company == 0x004C) classifyApple(v, vlen, p);
                }
                break;
            case 0x02: case 0x03:  // 16-bit service UUIDs
                for (uint8_t k = 0; k + 1 < vlen; k += 2) {
                    classifyService(static_cast<uint16_t>(v[k] | (v[k + 1] << 8)), nullptr, 0, p);
                }
                break;
            case 0x16:  // service data, 16-bit UUID
                if (vlen >= 2) {
                    classifyService(static_cast<uint16_t>(v[0] | (v[1] << 8)), v + 2,
                                    static_cast<uint8_t>(vlen - 2), p);
                }
                break;
            default:
                break;
        }
        i = static_cast<uint8_t>(i + 1 + l);
    }
}

// ---- the table --------------------------------------------------------------------------------

void sortDevices() {
    const uint32_t now = millis();
    for (int i = 0; i < g_count; ++i) g_order[i] = i;
    auto before = [now](const Device& a, const Device& b) {
        const bool fa = now - a.lastSeen < kFreshMs;
        const bool fb = now - b.lastSeen < kFreshMs;
        if (fa != fb) return fa;
        const bool ta = a.tracker != nullptr;
        const bool tb = b.tracker != nullptr;
        if (ta != tb) return ta;
        return a.rssi > b.rssi;
    };
    for (int i = 1; i < g_count; ++i) {
        const int v = g_order[i];
        int j = i - 1;
        while (j >= 0 && before(g_devs[v], g_devs[g_order[j]])) {
            g_order[j + 1] = g_order[j];
            --j;
        }
        g_order[j + 1] = v;
    }
    g_lastSort = now;
    g_sortDue = false;
}

Device* slotFor(const uint8_t* addr) {
    for (int i = 0; i < g_count; ++i) {
        if (memcmp(g_devs[i].addr, addr, 6) == 0) return &g_devs[i];
    }
    Device* d;
    if (g_count < kMaxDevices) {
        d = &g_devs[g_count];
        g_order[g_count] = g_count;
        ++g_count;
    } else {
        d = &g_devs[0];  // full: reuse the device not heard for the longest time
        for (int i = 1; i < g_count; ++i) {
            if (g_devs[i].lastSeen < d->lastSeen) d = &g_devs[i];
        }
    }
    memset(d, 0, sizeof(*d));
    return d;
}

void merge(const RawAdv& a) {
    Parsed p;
    parse(a.data, a.len, p);
    Device* d = slotFor(a.addr);
    const bool isNew = d->heard == 0;
    const uint32_t now = millis();
    memcpy(d->addr, a.addr, 6);
    d->addrType = a.addrType;
    if (p.name[0]) memcpy(d->name, p.name, sizeof(d->name));
    d->rssi = a.rssi;
    if (isNew || a.rssi > d->bestRssi) d->bestRssi = a.rssi;
    if (isNew || p.txPower != -128) d->txPower = p.txPower;
    if (p.company != 0xFFFF) d->company = p.company;
    else if (isNew) d->company = 0xFFFF;
    if (p.vendor[0]) d->vendor = p.vendor;
    else if (isNew) d->vendor = "";
    if (p.kind[0]) d->kind = p.kind;
    else if (isNew) d->kind = "";
    if (p.tracker) {
        d->tracker = p.tracker;
        d->separated = p.separated;
    }
    for (uint8_t i = 0; i < p.serviceCount; ++i) {  // keep every service seen, up to four
        bool known = false;
        for (uint8_t k = 0; k < d->serviceCount; ++k) known |= d->services[k] == p.services[i];
        if (!known && d->serviceCount < sizeof(d->services) / sizeof(d->services[0])) {
            d->services[d->serviceCount++] = p.services[i];
        }
    }
    if (isNew) d->firstSeen = now;
    d->lastSeen = now;
    ++d->heard;
    if (isNew) g_sortDue = true;
    if (g_observer != nullptr) g_observer(a.addr, a.addrType, a.rssi, a.data, a.len);
}

// ---- the radio --------------------------------------------------------------------------------

class Callbacks : public BLEAdvertisedDeviceCallbacks {
public:
    // Runs in the task of the Bluetooth stack: copy and hand over, nothing else.
    void onResult(BLEAdvertisedDevice dev) override {
        if (g_queue == nullptr) return;
        ++g_received;
        RawAdv a;
        unsigned int b[6];
        const String s = dev.getAddress().toString();
        if (sscanf(s.c_str(), "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) return;
        for (int i = 0; i < 6; ++i) a.addr[i] = static_cast<uint8_t>(b[i]);
        a.addrType = dev.getAddressType();
        a.rssi = static_cast<int8_t>(dev.getRSSI());
        const size_t len = dev.getPayloadLength();
        a.len = static_cast<uint8_t>(len < sizeof(a.data) ? len : sizeof(a.data));
        if (a.len) memcpy(a.data, dev.getPayload(), a.len);
        if (xQueueSend(g_queue, &a, 0) != pdTRUE) ++g_dropped;
    }
};

Callbacks g_callbacks;

bool initRadio() {
    if (g_inited) return true;
    g_queue = xQueueCreate(kQueueLength, sizeof(RawAdv));
    if (g_queue == nullptr) return false;
    BLEDevice::init("");
    g_scan = BLEDevice::getScan();
    if (g_scan == nullptr) return false;
    g_scan->setAdvertisedDeviceCallbacks(&g_callbacks, true, false);  // every advertisement, raw
    g_scan->setActiveScan(false);  // passive: never send scan requests
    g_scan->setInterval(100);
    g_scan->setWindow(99);
    g_inited = true;
    return true;
}

void formatSeen(uint32_t ms, char* buf, size_t size) {
    struct tm t;
    if (clock::local(t)) {
        const time_t at = time(nullptr) - static_cast<time_t>((millis() - ms) / 1000);
        localtime_r(&at, &t);
        strftime(buf, size, "%Y-%m-%d %H:%M:%S", &t);
    } else {
        snprintf(buf, size, "+%lus", static_cast<unsigned long>(ms / 1000));
    }
}

}  // namespace

void start() {
    if (g_running) return;
    if (!initRadio()) {
        MLOGE("ble", "the Bluetooth stack did not start");
        return;
    }
    g_running = true;
    MLOGI("ble", "scanner started (passive)");
}

void stop() {
    if (!g_running) return;
    g_running = false;
    if (g_scan) g_scan->stop();
    MLOGI("ble", "scanner stopped: %d devices", g_count);
}

bool running() { return g_running; }

bool controllerStarts() {
    if (BLEDevice::getInitialized() || btStarted()) return true;
    const bool ok = btStart();
    btStop();
    return ok;
}

void poll() {
    if (g_queue != nullptr) {
        RawAdv a;
        for (int i = 0; i < kPerPoll && xQueueReceive(g_queue, &a, 0) == pdTRUE; ++i) merge(a);
    }
    if (g_sortDue || (g_count > 1 && millis() - g_lastSort > 1000)) sortDevices();
    if (g_running && g_scan != nullptr && !g_scan->isScanning()) {
        const uint32_t now = millis();
        if (g_lastWindow != 0 && now - g_lastWindow < 500) return;  // a failed start: retry slowly
        g_lastWindow = now;
        if (g_scan->start(kWindowS, nullptr, false)) {  // false: the library drops its own list
            ++g_windows;
        } else {
            ++g_startFailures;
        }
    }
}

void clear() {
    g_count = 0;
    g_dropped = 0;
}

int count() { return g_count; }

int trackers() {
    int n = 0;
    for (int i = 0; i < g_count; ++i) {
        if (g_devs[i].tracker && fresh(g_devs[i])) ++n;
    }
    return n;
}

const Device& at(int index) { return g_devs[g_order[index]]; }
bool fresh(const Device& d) { return millis() - d.lastSeen < kFreshMs; }
uint32_t dropped() { return g_dropped; }
void setRawObserver(RawObserver cb) { g_observer = cb; }

Stats stats() { return {g_received, g_dropped, g_windows, g_startFailures}; }

const char* addressKind(const Device& d) {
    if (d.addrType == 0) return "public";
    switch (d.addr[0] >> 6) {  // the two top bits of a random address
        case 3: return "random static";
        case 1: return "random private";
        case 0: return "random non-resolvable";
        default: return "random";
    }
}

void servicesText(const Device& d, char* buf, size_t size) {
    size_t used = 0;
    buf[0] = '\0';
    for (uint8_t i = 0; i < d.serviceCount; ++i) {
        const int w = snprintf(buf + used, size - used, "%s%04X", used ? " " : "", d.services[i]);
        if (w < 0 || used + static_cast<size_t>(w) >= size) break;
        used += static_cast<size_t>(w);
    }
}

bool save(char* path, size_t size) {
    if (!files::newPath("ble", "csv", path, size)) return false;
    File f = SD.open(path, FILE_WRITE);
    if (!f) return false;
    f.print("address,address_type,name,rssi_last,rssi_best,tx_power,company,vendor,kind,tracker,separated,"
            "services,first_seen,last_seen,heard\n");
    char first[24], last[24], services[24];
    for (int i = 0; i < g_count; ++i) {
        const Device& d = at(i);
        formatSeen(d.firstSeen, first, sizeof(first));
        formatSeen(d.lastSeen, last, sizeof(last));
        f.printf("%02X:%02X:%02X:%02X:%02X:%02X,%s,\"", d.addr[0], d.addr[1], d.addr[2], d.addr[3], d.addr[4],
                 d.addr[5], addressKind(d));
        for (const char* c = d.name; *c; ++c) {
            if (*c == '"') f.print('"');
            f.print(*c);
        }
        char company[8] = "";
        if (d.company != 0xFFFF) snprintf(company, sizeof(company), "0x%04X", d.company);
        char tx[8] = "";
        if (d.txPower != -128) snprintf(tx, sizeof(tx), "%d", d.txPower);
        servicesText(d, services, sizeof(services));
        f.printf("\",%d,%d,%s,%s,%s,%s,%s,%s,%s,%s,%s,%lu\n", d.rssi, d.bestRssi, tx, company, d.vendor, d.kind,
                 d.tracker ? d.tracker : "", d.separated ? "yes" : "no", services, first, last,
                 static_cast<unsigned long>(d.heard));
    }
    f.close();
    MLOGI("ble", "%d devices saved to %s", g_count, path);
    return true;
}

}  // namespace blescan

namespace {

void printTable(Output& out) {
    out.printf("  %s, %d devices, %d trackers\r\n", blescan::running() ? "scanning" : "stopped", blescan::count(),
               blescan::trackers());
    if (blescan::count() > 0) out.println("   #  dBm  address            name / what it is");
    for (int i = 0; i < blescan::count(); ++i) {
        const blescan::Device& d = blescan::at(i);
        char what[64];
        if (d.tracker) {
            snprintf(what, sizeof(what), "TRACKER %s%s", d.tracker, d.separated ? ", away from owner" : "");
        } else if (d.vendor[0] || d.kind[0]) {
            snprintf(what, sizeof(what), "%s%s%s", d.vendor, d.vendor[0] && d.kind[0] ? " " : "", d.kind);
        } else if (d.serviceCount) {
            char services[24];
            blescan::servicesText(d, services, sizeof(services));
            snprintf(what, sizeof(what), "services %s", services);
        } else {
            what[0] = '\0';
        }
        out.printf("  %2d  %4d  %02X:%02X:%02X:%02X:%02X:%02X  %s%s%s%s\r\n", i + 1, d.rssi, d.addr[0], d.addr[1],
                   d.addr[2], d.addr[3], d.addr[4], d.addr[5], d.name, d.name[0] && what[0] ? "  " : "", what,
                   blescan::fresh(d) ? "" : "  [gone]");
    }
    const blescan::Stats s = blescan::stats();
    out.printf("  %lu advertisements received, %lu dropped; %lu scan windows, %lu refused\r\n",
               static_cast<unsigned long>(s.received), static_cast<unsigned long>(s.dropped),
               static_cast<unsigned long>(s.windows), static_cast<unsigned long>(s.startFailures));
}

void cmdBle(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printTable(out);
        return;
    }
    const char* sub = argv[1];
    if (equalsIgnoreCase(sub, "start")) {
        blescan::start();
        out.println("  scanning: 'ble' shows the devices, 'ble stop' stops");
    } else if (equalsIgnoreCase(sub, "stop")) {
        blescan::stop();
        printTable(out);
    } else if (equalsIgnoreCase(sub, "scan")) {
        const uint32_t seconds = argc > 2 ? static_cast<uint32_t>(atoi(argv[2])) : 5;
        const bool wasRunning = blescan::running();
        blescan::start();
        const uint32_t t0 = millis();
        while (millis() - t0 < (seconds ? seconds : 5) * 1000) {
            blescan::poll();
            delay(10);
        }
        if (!wasRunning) blescan::stop();
        blescan::poll();
        printTable(out);
    } else if (equalsIgnoreCase(sub, "save")) {
        char path[64];
        if (blescan::save(path, sizeof(path))) {
            out.printf("  saved %d devices to %s\r\n", blescan::count(), path);
        } else {
            out.println("  not saved: no SD card mounted, or it is full");
        }
    } else if (equalsIgnoreCase(sub, "clear")) {
        blescan::clear();
        out.println("  table cleared");
    } else {
        out.println("usage: ble [scan [seconds] | start | stop | save | clear]");
    }
}

class BleScanTool : public Tool {
public:
    const char* id() const override { return "blescan"; }
    const char* title() const override { return "Bluetooth scanner"; }
    ToolCategory category() const override { return ToolCategory::Bluetooth; }
    uint32_t requiredCaps() const override { return hal::CapBle; }

    void begin(CommandTable& commands) override {
        blescan::g_devs.data();  // the table in PSRAM, before any other task can touch it
        commands.add({"ble", "[scan [seconds] | start | stop | save | clear]",
                      "Bluetooth LE devices and trackers around (passive scan)", cmdBle, this});
    }
    void loop() override { blescan::poll(); }
};

}  // namespace

}  // namespace mantis

using mantis::BleScanTool;
MANTIS_TOOL(BleScanTool)
