// Mantis - TOTP accounts and the console tool. See auth.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "auth.h"

#include <Arduino.h>
#include <Preferences.h>
#include <strings.h>
#include <time.h>

#include <cstdio>
#include <cstring>

#include "core/clock.h"
#include "core/tool.h"
#include "mantis_totp.h"

namespace mantis {

namespace auth {

namespace {

constexpr int kMax = 8;
constexpr uint32_t kPeriod = 30;
constexpr const char* kNs = "mantisotp";

struct Account {
    char name[24];
    char secret[64];
};

Account g_acc[kMax];
int g_count = 0;
bool g_loaded = false;

void load() {
    if (g_loaded) return;
    g_loaded = true;
    g_count = 0;
    Preferences p;
    if (p.begin(kNs, true)) {
        const int n = p.getInt("cnt", 0);
        for (int i = 0; i < n && i < kMax; ++i) {
            char k[8];
            snprintf(k, sizeof(k), "n%d", i);
            String nm = p.getString(k, "");
            snprintf(k, sizeof(k), "s%d", i);
            String se = p.getString(k, "");
            if (nm.length() && se.length()) {
                strncpy(g_acc[g_count].name, nm.c_str(), sizeof(g_acc[g_count].name) - 1);
                g_acc[g_count].name[sizeof(g_acc[g_count].name) - 1] = '\0';
                strncpy(g_acc[g_count].secret, se.c_str(), sizeof(g_acc[g_count].secret) - 1);
                g_acc[g_count].secret[sizeof(g_acc[g_count].secret) - 1] = '\0';
                ++g_count;
            }
        }
        p.end();
    }
}

void save() {
    Preferences p;
    if (!p.begin(kNs, false)) return;
    p.clear();
    p.putInt("cnt", g_count);
    for (int i = 0; i < g_count; ++i) {
        char k[8];
        snprintf(k, sizeof(k), "n%d", i);
        p.putString(k, g_acc[i].name);
        snprintf(k, sizeof(k), "s%d", i);
        p.putString(k, g_acc[i].secret);
    }
    p.end();
}

uint64_t nowUtc() { return clock::valid() ? (uint64_t)time(nullptr) : 0; }

}  // namespace

int count() {
    load();
    return g_count;
}
const char* name(int i) {
    load();
    return (i >= 0 && i < g_count) ? g_acc[i].name : "";
}

int32_t code(int i) {
    load();
    if (i < 0 || i >= g_count || !clock::valid()) return -1;
    return totp::codeFor(g_acc[i].secret, nowUtc());
}

int secondsLeft() {
    if (!clock::valid()) return -1;
    return (int)(kPeriod - (nowUtc() % kPeriod));
}

bool add(const char* name, const char* base32Secret) {
    load();
    if (g_count >= kMax || name == nullptr || base32Secret == nullptr || name[0] == '\0') return false;
    uint8_t key[64];
    if (totp::base32Decode(base32Secret, key, sizeof(key)) <= 0) return false;  // validate the secret
    strncpy(g_acc[g_count].name, name, sizeof(g_acc[g_count].name) - 1);
    g_acc[g_count].name[sizeof(g_acc[g_count].name) - 1] = '\0';
    strncpy(g_acc[g_count].secret, base32Secret, sizeof(g_acc[g_count].secret) - 1);
    g_acc[g_count].secret[sizeof(g_acc[g_count].secret) - 1] = '\0';
    ++g_count;
    save();
    return true;
}

bool remove(const char* name) {
    load();
    for (int i = 0; i < g_count; ++i) {
        if (strcasecmp(g_acc[i].name, name) == 0) {
            for (int j = i; j < g_count - 1; ++j) g_acc[j] = g_acc[j + 1];
            --g_count;
            save();
            return true;
        }
    }
    return false;
}

void clear() {
    load();
    g_count = 0;
    save();
}

}  // namespace auth

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdTotp(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 4 && equalsIgnoreCase(argv[1], "add")) {
        if (auth::add(argv[2], argv[3])) out.printf("  added %s\r\n", argv[2]);
        else out.println("  could not add (full, or not a valid base32 secret)");
        return;
    }
    if (argc >= 3 && equalsIgnoreCase(argv[1], "del")) {
        out.println(auth::remove(argv[2]) ? "  removed" : "  no such account");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "clear")) {
        auth::clear();
        out.println("  cleared");
        return;
    }
    const int n = auth::count();
    if (n == 0) {
        out.println("  no accounts - 'totp add <name> <base32-secret>'");
        return;
    }
    if (!mantis::clock::valid()) {
        out.println("  set the clock first (tool 'time')");
        return;
    }
    out.printf("  %d second%s left\r\n", auth::secondsLeft(), auth::secondsLeft() == 1 ? "" : "s");
    for (int i = 0; i < n; ++i) {
        const int32_t c = auth::code(i);
        if (c >= 0) out.printf("  %-16s %06ld\r\n", auth::name(i), (long)c);
        else out.printf("  %-16s ------\r\n", auth::name(i));
    }
}

class TotpTool : public Tool {
public:
    const char* id() const override { return "totp"; }
    const char* title() const override { return "TOTP"; }
    ToolCategory category() const override { return ToolCategory::System; }
    uint32_t requiredCaps() const override { return 0; }

    void begin(CommandTable& commands) override {
        commands.add({"totp", "[add <name> <secret> | del <name> | clear]",
                      "Two-factor (TOTP) codes from a shared secret", cmdTotp, this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::TotpTool;
MANTIS_TOOL(TotpTool)
