// Mantis - tool "gatt": GATT explorer (BLE central). See gatt.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "gatt.h"

#include <Arduino.h>
#include <BLEDevice.h>

#include <cstdio>
#include <cstring>

#include "core/psram.h"
#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_gatt.h"
#include "tools/blescan/blescan.h"

namespace mantis {

namespace gatt {

namespace {

constexpr int kMaxNodes = 48;
constexpr uint32_t kConnectMs = 6000;

PsramArray<Node, kMaxNodes> g_nodes;  // in PSRAM (core/psram.h)
int g_count = 0;
bool g_busy = false;
BLEClient* g_client = nullptr;

void addNode(uint8_t level, const char* uuid, uint8_t props) {
    if (g_count >= kMaxNodes) return;
    Node& n = g_nodes[g_count++];
    n.level = level;
    strncpy(n.uuid, uuid ? uuid : "", sizeof(n.uuid) - 1);
    n.uuid[sizeof(n.uuid) - 1] = '\0';
    n.props = props;
    const char* name = uuidName(shortUuid(n.uuid));
    strncpy(n.name, name, sizeof(n.name) - 1);
    n.name[sizeof(n.name) - 1] = '\0';
}

}  // namespace

bool explore(const uint8_t* addr, uint8_t type, char* status, size_t statusSize) {
    auto say = [&](const char* s) {
        if (status && statusSize) {
            strncpy(status, s, statusSize - 1);
            status[statusSize - 1] = '\0';
        }
    };
    g_busy = true;
    g_count = 0;

    blescan::stop();           // scanning and connecting cannot share the controller
    BLEDevice::init("");       // no-op if the stack is already up
    if (g_client == nullptr) g_client = BLEDevice::createClient();

    uint8_t a[6];
    memcpy(a, addr, 6);
    BLEAddress address(a, type);
    if (!g_client->connect(address, type, kConnectMs)) {
        if (g_client->isConnected()) g_client->disconnect();
        g_busy = false;
        say("could not connect");
        MLOGW("gatt", "connect failed");
        return false;
    }

    std::map<std::string, BLERemoteService*>* services = g_client->getServices();
    if (services != nullptr) {
        for (auto& sv : *services) {
            BLERemoteService* s = sv.second;
            addNode(0, s->getUUID().toString().c_str(), 0);
            std::map<std::string, BLERemoteCharacteristic*>* chars = s->getCharacteristics();
            if (chars == nullptr) continue;
            for (auto& ch : *chars) {
                BLERemoteCharacteristic* c = ch.second;
                uint8_t p = 0;
                if (c->canBroadcast()) p |= PropBroadcast;
                if (c->canRead()) p |= PropRead;
                if (c->canWriteNoResponse()) p |= PropWriteNR;
                if (c->canWrite()) p |= PropWrite;
                if (c->canNotify()) p |= PropNotify;
                if (c->canIndicate()) p |= PropIndicate;
                addNode(1, c->getUUID().toString().c_str(), p);
            }
        }
    }
    g_client->disconnect();
    g_busy = false;

    int svc = 0;
    for (int i = 0; i < g_count; ++i) {
        if (g_nodes[i].level == 0) ++svc;
    }
    char msg[48];
    snprintf(msg, sizeof(msg), "%d service%s", svc, svc == 1 ? "" : "s");
    say(msg);
    MLOGI("gatt", "explored: %d services, %d nodes", svc, g_count);
    return true;
}

int count() { return g_count; }
const Node& node(int i) { return g_nodes[i]; }
bool busy() { return g_busy; }

}  // namespace gatt

// ---- console ----------------------------------------------------------------------------------

namespace {

uint8_t typeForAddr(const uint8_t* addr) {
    const int n = blescan::count();
    for (int i = 0; i < n; ++i) {
        const blescan::Device& d = blescan::at(i);
        if (memcmp(d.addr, addr, 6) == 0) return d.addrType;
    }
    return 0;  // default: public
}

void printNodes(Output& out) {
    const int n = gatt::count();
    char props[24];
    for (int i = 0; i < n; ++i) {
        const gatt::Node& nd = gatt::node(i);
        if (nd.level == 0) {
            out.printf("  service %s %s\r\n", nd.uuid, nd.name[0] ? nd.name : "");
        } else {
            gatt::propsText(nd.props, props, sizeof(props));
            out.printf("    char  %s %-18s %s\r\n", nd.uuid, nd.name[0] ? nd.name : "", props);
        }
    }
}

void cmdGatt(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        if (gatt::count() > 0) printNodes(out);
        else out.println("usage: gatt <address>   (connects to it and lists its GATT)");
        return;
    }
    unsigned b[6];
    if (sscanf(argv[1], "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) {
        out.println("  give an address, like C3:00:11:22:33:44");
        return;
    }
    uint8_t addr[6];
    for (int i = 0; i < 6; ++i) addr[i] = static_cast<uint8_t>(b[i]);
    out.println("  connecting...");
    char status[48];
    if (gatt::explore(addr, typeForAddr(addr), status, sizeof(status))) {
        out.printf("  %s\r\n", status);
        printNodes(out);
    } else {
        out.printf("  %s\r\n", status);
    }
}

class GattTool : public Tool {
public:
    const char* id() const override { return "gatt"; }
    const char* title() const override { return "GATT explorer"; }
    ToolCategory category() const override { return ToolCategory::Bluetooth; }
    uint32_t requiredCaps() const override { return hal::CapBle; }

    void begin(CommandTable& commands) override {
        gatt::g_nodes.data();  // the table in PSRAM, before any other task can touch it
        commands.add({"gatt", "<address>", "Connect to a BLE device and list its GATT services", cmdGatt, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::GattTool;
MANTIS_TOOL(GattTool)
