// Mantis - small geo helpers: distance between two positions and circular zones.
//
// Pure C++, no hardware. Used by the GPS exclusion zones (a centre and a radius, tools/gps/zones):
// inside one, the tools that log a position leave it out (privacy, e.g. around your home). The distance is an
// equirectangular approximation, accurate to a fraction of a percent over the few-kilometre ranges a
// zone uses. Host tests: test/test_geo.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

namespace mantis::geo {

// Approximate distance in metres between two latitude/longitude points (decimal degrees).
double distanceMeters(double lat1, double lon1, double lat2, double lon2);

// True if (lat, lon) lies within `radiusMeters` of the centre (centerLat, centerLon).
bool withinRadius(double lat, double lon, double centerLat, double centerLon, double radiusMeters);

}  // namespace mantis::geo
