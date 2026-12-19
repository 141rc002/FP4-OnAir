// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// Smooth scrolling clock, line easing and the per-pixel min/max band (app/gfx/spec_motion.h).
#include "../../app/gfx/spec_flat.h"
#include "../../app/gfx/spec_motion.h"
#include <cstdio>
#include <random>

static int fails = 0;
static void check(bool ok, const char* w) { if (!ok) { printf("FAIL: %s\n", w); fails++; } }

int main() {
    // rows every 1/30 s with +-8 ms jitter, the screen at 120 Hz: the slide never goes back, stays within a row, moves evenly
    {
        std::mt19937 rng(7);
        std::uniform_real_distribution<double> jit(-0.008, 0.008);
        const double rowDt = 1.0 / 30, dtF = 1.0 / 120;
        std::vector<double> arrive;
        for (int i = 0; i < 400; i++) arrive.push_back(i * rowDt + jit(rng));
        std::sort(arrive.begin(), arrive.end());
        smot::ScrollClock c;
        double prevPos = -1, maxStep = 0, firstPos = -1, lastPos = 0, lastT = 0;
        long long rows = 0;
        size_t next = 0;
        bool okBound = true, okMono = true;
        for (double t = 0; t < 12.0; t += dtF) {
            while (next < arrive.size() && arrive[next] <= t) { next++; rows++; }
            const double f = c.step(t, rows, rowDt, true);
            okBound = okBound && f >= 0 && f <= 1;
            if (rows > 0) {
                const double pos = (double)(rows - 1) + f;
                if (prevPos >= 0) { okMono = okMono && pos >= prevPos - 1e-12; if (t > 2) maxStep = std::max(maxStep, pos - prevPos); }
                if (firstPos < 0 && t > 2) { firstPos = pos; lastT = t; }
                prevPos = pos; lastPos = pos;
                if (t > 2) { /* keep the last */ }
                (void)lastT;
            }
        }
        check(okBound, "the slide stays within 0..1 of a row");
        check(okMono, "the picture never moves backwards");
        const double ideal = dtF / rowDt;   // a quarter of a row per frame
        check(maxStep < 3.0 * ideal, "no frame moves the picture by more than 3x the even step (no jumps)");
        const double speed = (lastPos - firstPos) / (12.0 - 2.0);
        check(std::fabs(speed - 30.0) < 0.6, "the mean speed is the row rate");
    }
    // the old method (time since the row arrived) jumps back when a row comes early: the clock does not
    {
        smot::ScrollClock c;
        const double rowDt = 1.0 / 30;
        c.step(0, 1, rowDt, true);
        double f = 0;
        for (double t = 0.004; t < 0.02; t += 0.004) f = c.step(t, 1, rowDt, true);   // 20 ms in: a row due at 33 ms comes at 22 ms (early)
        const double before = 0.0 + f;
        const double after = c.step(0.022, 2, rowDt, true);
        check(1.0 + after >= before, "an early row does not move the picture back");
    }
    // a stall (no row for a long time): the slide waits at one row; a paused or unknown clock gives 0; a jump of rows restarts it
    {
        smot::ScrollClock c;
        double f = 0;
        for (double t = 0; t < 1.0; t += 1.0 / 60) f = c.step(t, 5, 1.0 / 30, true);
        check(std::fabs(f - 1.0) < 1e-9, "a stalled row stream holds the picture one row behind");
        check(c.step(1.1, 5, 1.0 / 30, false) == 0, "paused: no slide");
        check(c.step(1.2, 500, 1.0 / 30, true) == 0, "a big jump of rows starts again");
    }
    // easing: even whatever the frame rate, snaps over a big gap or a size change
    {
        std::vector<float> a60(4, 0.f), a120(4, 0.f), tg(4, 10.f);
        for (int i = 0; i < 6; i++) smot::ease(a60, tg, 1.0 / 60, 0.02);
        for (int i = 0; i < 12; i++) smot::ease(a120, tg, 1.0 / 120, 0.02);
        check(std::fabs(a60[0] - a120[0]) < 1e-4f, "easing gives the same picture at 60 and 120 Hz");
        check(a60[0] > 5.f && a60[0] < 10.f, "easing moves part of the way");
        std::vector<float> far(2, 0.f), tf(2, 60.f);
        smot::ease(far, tf, 0.016, 0.02);
        check(far[0] == 60.f, "a gap over 30 dB snaps");
        std::vector<float> s(3, 1.f);
        smot::ease(s, tg, 0.016, 0.02);
        check(s.size() == 4 && s[0] == 10.f, "a new size takes the target");
    }
    // min/max per pixel: 1000 bins onto 100 pixels
    {
        std::vector<float> y(1000);
        for (size_t i = 0; i < y.size(); i++) y[i] = -80.f + (float)((i * 37) % 11);
        y[503] = -20.f; y[507] = -95.f;
        std::vector<float> mn, mx;
        check(smot::bandMinMax(y.data(), y.size(), 0.0, 1.0, 0.0, 1000.0, 100, mn, mx), "band computed");
        check(mn.size() == 100 && mx.size() == 100, "one pair per pixel");
        bool ok = true;
        for (int c = 0; c < 100; c++) {
            float lo = 1e9f, hi = -1e9f;
            for (int i = c * 10; i < c * 10 + 10; i++) { lo = std::min(lo, y[(size_t)i]); hi = std::max(hi, y[(size_t)i]); }
            ok = ok && mn[(size_t)c] == lo && mx[(size_t)c] == hi;
        }
        check(ok, "each pixel holds the exact lowest and highest bin");
        check(mx[50] == -20.f && mn[50] == -95.f, "a peak and a dip in one pixel are both kept");
        // zoomed in (bins sparser than pixels): no band
        std::vector<float> a, b;
        smot::bandMinMax(y.data(), 20, 0.0, 1.0, 0.0, 20.0, 200, a, b);
        bool same = true;
        for (size_t i = 0; i < a.size(); i++) same = same && a[i] == b[i];
        check(same, "zoomed in the band closes to the line");
    }
    // even background: a floor that rolls off towards the edges, noise like a periodogram, a carrier near the edge
    {
        const size_t n = 4096, kc = 3300;
        std::vector<float> fl(n);
        for (size_t i = 0; i < n; i++) { const double u = ((double)i + 0.5) / n * 2 - 1; fl[i] = (float)(-90.0 - 14.0 * std::pow(std::fabs(u), 4.0) - 3.0 * u * u); }
        std::mt19937 rng(11);
        std::uniform_real_distribution<double> uni(1e-9, 1.0);
        sflat::Flattener ft;
        std::vector<float> d(n), out;
        for (int f = 0; f < 600; f++) {
            for (size_t i = 0; i < n; i++) {
                double pw = std::pow(10.0, fl[i] / 10.0) * -std::log(uni(rng));
                if (i == kc) pw += std::pow(10.0, (fl[i] + 30.0) / 10.0);   // a carrier 30 dB over its floor
                d[i] = (float)(10.0 * std::log10(pw));
            }
            ft.update(d.data(), n);
        }
        check(ft.ready(), "the floor is followed");
        // the floor after the correction is flat within 1 dB (the true floor plus the correction, away from the carrier's bins)
        float lo = 1e9f, hi = -1e9f;
        for (size_t i = 0; i < n; i++) { const float v = fl[i] + ft.corr[i]; lo = std::min(lo, v); hi = std::max(hi, v); }
        printf("flattened floor spread %.2f dB (before: 17 dB)\n", hi - lo);
        check(hi - lo < 1.0f, "a sloped floor is flat within 1 dB");
        std::vector<float> fm(fl), fc(n);
        for (size_t i = 0; i < n; i++) fc[i] = fl[i] + ft.corr[i];
        std::nth_element(fm.begin(), fm.begin() + (long)(n / 2), fm.end());
        std::nth_element(fc.begin(), fc.begin() + (long)(n / 2), fc.end());
        check(std::fabs(fm[n / 2] - fc[n / 2]) < 0.5f, "the median level of the floor is what it was");
        // the carrier keeps its height above the noise around it
        ft.apply(d.data(), n, out);
        auto around = [&](const std::vector<float>& v) { double s = 0; int m = 0; for (size_t i = kc - 40; i <= kc + 40; i++) if (i < kc - 3 || i > kc + 3) { s += std::pow(10.0, v[i] / 10.0); m++; } return 10.0 * std::log10(s / m); };
        const double hIn = d[kc] - around(d), hOut = out[kc] - around(out);
        check(std::fabs(hIn - hOut) < 0.5, "a carrier keeps its height above the floor within 0.5 dB");
        check(ft.corr[n - 20] > 5.f && ft.corr[20] > 5.f, "the edges, where the floor is low, are lifted");
        // a carrier that stays on for the whole run does not pull the floor under it
        check(std::fabs(ft.corr[kc] - ft.corr[kc - 150]) < 12.f, "the floor shape is not pulled by the carrier");
    }
    if (!fails) printf("spec_motion: all ok\n");
    return fails ? 1 : 0;
}
