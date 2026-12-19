// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// An even waterfall background across the band (display only; tested in tests/app/test_spec_motion.cpp). Most radios roll off towards the
// edges of the span, so the noise there shows darker. The floor is followed per bin by a running low quantile (a step up of p, a step
// down of 1 - p, a few hundredths of a dB a frame: it settles where a share p of the frames lies below, so a carrier that comes and goes
// does not move it, and a slow drift is followed). The per bin estimates are reduced to segment medians (a carrier narrower than half a
// segment does not count) and joined linearly: the SHAPE of the floor. The correction adds ref - shape(i) to bin i, ref being the median of
// the shape, so the level at the middle of the band is exactly what it was, a carrier keeps its height above the floor around it, and
// nothing but the picture is touched: markers, readouts, recordings and decoders read the frames as they are.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace sflat {

struct Flattener {
    float p = 0.2f;                  // the quantile followed (a fifth of the frames lie below it)
    float eta0 = 3.f, etaMin = 0.03f;   // the step in dB a frame: large while starting, then slow
    float maxCorr = 20.f;            // the correction stays within +-maxCorr dB
    int every = 8;                   // the correction is made again every this many frames
    std::vector<float> est, corr, seg, tmp;
    size_t frames = 0;

    void reset() { est.clear(); corr.clear(); frames = 0; }
    bool ready() const { return !corr.empty() && frames >= 16; }

    // one frame of n bins (dB): the per bin estimate moves, and now and then the correction is made again
    void update(const float* d, size_t n) {
        if (n < 64) { reset(); return; }
        if (est.size() != n) { reset(); est.assign(d, d + n); for (float& e : est) if (!std::isfinite(e)) e = -120.f; corr.assign(n, 0.f); }
        const float eta = std::max(etaMin, eta0 / (1.f + (float)frames * (1.f / 16.f)));
        const float up = eta * p, down = eta * (1.f - p);
        float* e = est.data();
        for (size_t i = 0; i < n; i++) {
            const float v = d[i];
            if (!std::isfinite(v)) continue;
            e[i] += v < e[i] ? -down : up;
        }
        frames++;
        if (frames == 16 || (frames > 16 && frames % (size_t)std::max(1, every) == 0)) rebuild();
    }

    // corr from est: segment medians, joined linearly, relative to the median of the shape
    void rebuild() {
        const size_t n = est.size();
        const size_t S = std::max<size_t>(8, std::min<size_t>(256, n / 32));
        seg.assign(S, 0.f);
        for (size_t s = 0; s < S; s++) {
            const size_t a = s * n / S, b = (s + 1) * n / S;
            tmp.assign(est.begin() + (long)a, est.begin() + (long)b);
            const size_t m = tmp.size() / 2;
            std::nth_element(tmp.begin(), tmp.begin() + (long)m, tmp.end());
            seg[s] = tmp[m];
        }
        tmp = seg;
        std::nth_element(tmp.begin(), tmp.begin() + (long)(S / 2), tmp.end());
        const float ref = tmp[S / 2];
        for (size_t i = 0; i < n; i++) {
            const double u = ((double)i + 0.5) * (double)S / (double)n - 0.5;   // in segment centres
            const double uc = std::min((double)S - 1, std::max(0.0, u));
            const size_t s0 = std::min(S - 2, (size_t)uc), s1 = s0 + 1;
            const double f = u - (double)s0;   // beyond the outer centres: the line of the outer two continues (the roll-off does not stop there)
            const float shape = seg[s0] + (seg[s1] - seg[s0]) * (float)f;
            corr[i] = std::min(maxCorr, std::max(-maxCorr, ref - shape));
        }
    }

    // out = d + correction (n bins); the frame as it is until the floor has been followed for a moment
    void apply(const float* d, size_t n, std::vector<float>& out) const {
        out.assign(d, d + n);
        if (!ready() || corr.size() != n) return;
        for (size_t i = 0; i < n; i++) out[i] += corr[i];
    }
    // the correction at the fraction u (0..1) of the band, for a readout that has to show the level as measured
    float corrAt(double u) const {
        if (!ready() || corr.empty()) return 0.f;
        return corr[std::min(corr.size() - 1, (size_t)std::max(0.0, u * (double)corr.size()))];
    }
};

}   // namespace sflat
