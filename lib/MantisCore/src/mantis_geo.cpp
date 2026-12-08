// Mantis - geo helpers. See mantis_geo.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_geo.h"

#include <cmath>

namespace mantis::geo {

namespace {
constexpr double kMetersPerDegree = 111320.0;  // along a meridian; good enough for zones
constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
}  // namespace

double distanceMeters(double lat1, double lon1, double lat2, double lon2) {
    const double dLat = (lat2 - lat1) * kMetersPerDegree;
    const double meanLatRad = ((lat1 + lat2) * 0.5) * kDegToRad;
    const double dLon = (lon2 - lon1) * kMetersPerDegree * cos(meanLatRad);
    return sqrt(dLat * dLat + dLon * dLon);
}

bool withinRadius(double lat, double lon, double centerLat, double centerLon, double radiusMeters) {
    return distanceMeters(lat, lon, centerLat, centerLon) <= radiusMeters;
}

}  // namespace mantis::geo
