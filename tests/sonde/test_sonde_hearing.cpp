// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// Radiosonde hearing help (dect2/sonde/sonde_hearing.h) on a synthetic 0.1 x 0.1 degree tile: flat ground, a descent 10 km away is
// heard low, a ridge across the line hides it, the best spot finds the far side of the ridge, cancel and missing terrain give ok false.
#include "dect2/sonde/sonde_hearing.h"
#include <cmath>
#include <cstdio>
#include "../common/test_util.h"
using namespace dect2;
using namespace dect2::sondepred;

namespace {
const double kFreq = 403.0, kRxLat = 0.05, kRxLon = 0.003, kLandLat = 0.05, kLandLon = 0.0929;   // 10 km apart on the equator

prop::Terrain makeTile(bool ridge) {
    prop::ElevTile e;
    e.name = "synthetic";
    e.latTop = 0.1; e.lonLeft = 0;
    e.dLat = e.dLon = 1.0 / 3600;   // 1 arc-second
    e.w = e.h = 361;
    e.z.assign(static_cast<size_t>(e.w) * e.h, 100);
    if (ridge) {   // a north-south ridge 400 m high and ~300 m wide, 5 km east of the receiver (lon 0.003 + 5 km = 0.0479)
        const int c0 = static_cast<int>(std::lround((0.0479 - 0.0) / e.dLon));
        for (int y = 0; y < e.h; y++)
            for (int x = c0 - 2; x <= c0 + 2; x++) e.z[static_cast<size_t>(y) * e.w + x] = 500;
    }
    prop::Terrain t;
    t.tiles.push_back(e);
    return t;
}
// a vertical fall at the landing point, one point per 5 m
std::vector<PathPoint> fall() {
    std::vector<PathPoint> p;
    for (double a = 3100; a >= 100; a -= 5) p.push_back({kLandLat, kLandLon, a, 0});
    return p;
}
}

int main() {
    const prop::Terrain flat = makeTile(false), ridge = makeTile(true);
    const auto path = fall();

    HearResult a = lowestHeard(flat, kRxLat, kRxLon, 30, path, kFreq);
    CHECK(a.ok && a.lowestAglM < 60, "flat: ok %d lowest %.0f", a.ok, a.lowestAglM);
    HearResult a2 = lowestHeard(flat, kRxLat, kRxLon, 2, path, kFreq);
    CHECK(a2.ok && a2.lowestAglM > a.lowestAglM, "a lower receiver hears higher: %.0f vs %.0f", a2.lowestAglM, a.lowestAglM);

    HearResult b = lowestHeard(ridge, kRxLat, kRxLon, 30, path, kFreq);
    CHECK(b.ok && b.lowestAglM > 300 && !b.toGround, "ridge: ok %d lowest %.0f", b.ok, b.lowestAglM);

    SpotResult s = bestSpot(ridge, path, kRxLat, kRxLon, kFreq, 5, 300);
    CHECK(s.ok && s.lowestAglM < 60, "spot: ok %d lowest %.0f", s.ok, s.lowestAglM);
    const double dLand = prop::greatCircleKm(s.lat, s.lon, kLandLat, kLandLon);
    CHECK(s.ok && dLand <= 5.01, "spot %.2f km from the landing, inside the 5 km radius", dLand);
    CHECK(s.ok && std::fabs(s.distFromRxKm - prop::greatCircleKm(kRxLat, kRxLon, s.lat, s.lon)) < 1e-6, "distance from the receiver");

    int calls = 0;
    SpotResult c = bestSpot(ridge, path, kRxLat, kRxLon, kFreq, 5, 300, [&] { calls++; return true; });
    CHECK(!c.ok && calls == 1, "cancel: ok %d, asked %d times", c.ok, calls);

    HearResult d = lowestHeard(ridge, 10.0, 10.0, 30, path, kFreq);
    CHECK(!d.ok, "receiver outside the tile: ok false");
    std::vector<PathPoint> away = {{20.0, 20.0, 100, 0}};
    CHECK(!lowestHeard(ridge, kRxLat, kRxLon, 30, away, kFreq).ok, "path outside the tile: ok false");
    CHECK(!bestSpot(ridge, away, kRxLat, kRxLon, kFreq, 5, 300).ok, "spot: path outside the tile");
    CHECK(!lowestHeard(prop::Terrain{}, kRxLat, kRxLon, 30, path, kFreq).ok, "no terrain: ok false");
    CHECK(!lowestHeard(ridge, kRxLat, kRxLon, 30, std::vector<PathPoint>{}, kFreq).ok, "empty path: ok false");
    return testSummary("sonde hearing");
}
