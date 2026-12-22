// Mantis - GPS exclusion zones. See zones.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "zones.h"

#include <Preferences.h>

#include <cstdio>
#include <cstring>

#include "mantis_geo.h"

namespace mantis::zones {

namespace {

// The zones started in the Wardrive tool: the NVS namespace and keys stay those it used, and the record
// keeps its layout, so the zones set before survive the move. The names came later, in a key of their
// own: a zone without one is shown as "Zone <n>".
constexpr char kPrefs[] = "wardrive";
struct Zone {
    double lat;
    double lon;
    float radius;
};
Zone g_zones[kMax];
char g_names[kMax][kNameMax + 1];
int g_count = 0;
bool g_loaded = false;

void load() {
    if (g_loaded) return;
    g_loaded = true;
    memset(g_names, 0, sizeof(g_names));
    Preferences p;
    if (p.begin(kPrefs, true)) {
        g_count = p.getInt("zonen", 0);
        if (g_count < 0) g_count = 0;
        if (g_count > kMax) g_count = kMax;
        if (g_count > 0) p.getBytes("zones", g_zones, sizeof(Zone) * g_count);
        if (g_count > 0 && p.isKey("zonename")) p.getBytes("zonename", g_names, sizeof(g_names));
        p.end();
    }
    for (int i = 0; i < kMax; ++i) g_names[i][kNameMax] = '\0';
}

void save() {
    Preferences p;
    if (p.begin(kPrefs, false)) {
        p.putInt("zonen", g_count);
        // Only the count is read back when it is 0, so stale zone bytes are never used: no remove,
        // which would log an error when the key was never written.
        if (g_count > 0) {
            p.putBytes("zones", g_zones, sizeof(Zone) * g_count);
            p.putBytes("zonename", g_names, sizeof(g_names));
        }
        p.end();
    }
}

void setName(int i, const char* name) {
    memset(g_names[i], 0, sizeof(g_names[i]));
    if (name != nullptr) strlcpy(g_names[i], name, sizeof(g_names[i]));
}

}  // namespace

int count() {
    load();
    return g_count;
}

void at(int i, double& lat, double& lon, float& radius) {
    load();
    if (i < 0 || i >= g_count) {
        lat = lon = 0;
        radius = 0;
        return;
    }
    lat = g_zones[i].lat;
    lon = g_zones[i].lon;
    radius = g_zones[i].radius;
}

void name(int i, char* out, size_t n) {
    load();
    if (n == 0) return;
    if (i >= 0 && i < g_count && g_names[i][0] != '\0') strlcpy(out, g_names[i], n);
    else snprintf(out, n, "Zone %d", i + 1);
}

const char* label(int i) {
    load();
    return (i >= 0 && i < g_count) ? g_names[i] : "";
}

bool add(double lat, double lon, float radius, const char* name) {
    load();
    if (g_count >= kMax) return false;
    g_zones[g_count] = {lat, lon, radius};
    setName(g_count, name);
    ++g_count;
    save();
    return true;
}

void rename(int i, const char* name) {
    load();
    if (i < 0 || i >= g_count) return;
    setName(i, name);
    save();
}

void remove(int i) {
    load();
    if (i < 0 || i >= g_count) return;
    for (int k = i; k + 1 < g_count; ++k) {
        g_zones[k] = g_zones[k + 1];
        memcpy(g_names[k], g_names[k + 1], sizeof(g_names[k]));
    }
    --g_count;
    setName(g_count, "");
    save();
}

void clear() {
    load();
    g_count = 0;
    memset(g_names, 0, sizeof(g_names));
    save();
}

int inside(double lat, double lon) {
    load();
    for (int i = 0; i < g_count; ++i)
        if (geo::withinRadius(lat, lon, g_zones[i].lat, g_zones[i].lon, g_zones[i].radius)) return i;
    return -1;
}

double distanceTo(int i, double lat, double lon) {
    load();
    if (i < 0 || i >= g_count) return 0;
    return geo::distanceMeters(lat, lon, g_zones[i].lat, g_zones[i].lon);
}

}  // namespace mantis::zones
