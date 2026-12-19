// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// Smooth motion of the spectrum and the waterfall, and the spread band behind the trace (pure maths, no ImGui; tested in
// tests/app/test_spec_motion.cpp):
//  - ScrollClock: the waterfall's slide by a part of a row on every screen refresh. Rows arrive about 30 a second, a little unevenly; the
//    slide is a phase-locked clock that runs at the row rate and is pulled gently to the middle of the row interval, so an early or late
//    row never makes the picture jump back, and it never lags the newest row by more than one row.
//  - ease(): the spectrum line moving to each new frame (frame-rate independent exponential easing).
//  - bandMinMax(): the lowest and the highest level inside each screen pixel column, for the soft band behind the line.
#pragma once
#include "spec_look.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace smot {

struct ScrollClock {
    double pos = 0, lastT = 0;      // pos: absolute position in rows (the newest row's number plus the part of a row slid)
    long long lastRows = -1;
    // rows: rows written so far (the newest is number rows - 1); returns the part of a row (0..1) to slide the picture by at time `now`.
    // live false (paused, fast rows, nothing yet): 0, and the clock starts again.
    double step(double now, long long rows, double rowDt, bool live) {
        if (!live || rows <= 0 || !(rowDt > 0) || !std::isfinite(now)) { lastRows = -1; return 0; }
        const double R = (double)(rows - 1);
        if (lastRows < 0 || rows < lastRows || rows - lastRows > 3 || now < lastT) { pos = R; lastRows = rows; lastT = now; return 0; }
        const double dt = std::min(0.25, now - lastT);
        double p = pos + dt / rowDt;                                   // runs at the row rate
        p += (R + 0.5 - p) * std::min(1.0, dt / (8.0 * rowDt));       // phase lock: towards the middle of the row interval
        p = std::max(p, pos);                                          // never backwards
        p = std::min(R + 1.0, std::max(R, p));                         // at most one row behind, never ahead of the newest row
        pos = p; lastRows = rows; lastT = now;
        return p - R;
    }
};

// v moves towards target by the share of the gap that dt seconds of easing with time constant tau cover (the same picture at 60 or 120 Hz).
// Sizes that differ, or a gap over snapDb (a retune, a new range): v jumps to the target.
inline void ease(std::vector<float>& v, const std::vector<float>& target, double dt, double tau, float snapDb = 30.f) {
    if (v.size() != target.size() || !(tau > 0)) { v = target; return; }
    const float k = (float)(1.0 - std::exp(-std::max(0.0, dt) / tau));
    for (size_t i = 0; i < v.size(); i++) {
        const float t = target[i];
        if (!std::isfinite(t) || !std::isfinite(v[i]) || std::fabs(t - v[i]) > snapDb) v[i] = t;
        else v[i] += (t - v[i]) * k;
    }
}

// the lowest (mn) and highest (mx) level inside each of px pixel columns of [lo, hi] from bins at x0 + i * dx; where the bins are sparser than
// the pixels both are the interpolated line (no band). false when there is nothing to show.
inline bool bandMinMax(const float* y, size_t n, double x0, double dx, double lo, double hi, int px, std::vector<float>& mn, std::vector<float>& mx) {
    return slook::decimate(y, n, x0, dx, lo, hi, px, slook::InterpLinear, true, mn) && slook::decimate(y, n, x0, dx, lo, hi, px, slook::InterpLinear, false, mx);
}

}   // namespace smot
