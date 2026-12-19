// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors
#pragma once
// Spectral reassignment for the display spectrum ("Sharper detail"): the power of a strong bin is moved from the centre of its bin to the
// frequency the energy really sits at, which narrows tones and lines in the spectrum and waterfall.
//
// Three transforms of the same block: with the window h, with its derivative dh, and with the time-weighted window th (t * h, t counted
// from the middle of the window). For X_h != 0:
//   frequency   f_hat = k - Im(X_dh / X_h) * N / (2 pi)          (bins; Im is in radians a sample)
//   time        t_hat = c + Re(X_th / X_h),  c = (N - 1) / 2     (samples; 0 .. N-1 inside the block)
// Only bins clearly above the block's mean power are moved; the rest keep their power. A bin whose t_hat falls outside the window stays where
// it is (its energy came from outside the block). Power is moved, never made or lost, so the total stays the same.
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace dect2 { namespace reassign {

constexpr float kThreshold = 4.0f;   // a bin is moved when its power is over this multiple of the block mean (6 dB)

// dw: the derivative of the window (central difference, per sample); tw: t * w with t from the middle of the window
inline void makeWindows(const float* w, int n, float* dw, float* tw) {
    const double c = 0.5 * (n - 1);
    for (int i = 0; i < n; i++) {
        const float a = i > 0 ? w[i - 1] : 0.f, b = i + 1 < n ? w[i + 1] : 0.f;
        dw[i] = 0.5f * (b - a);
        tw[i] = (float)((i - c) * w[i]);
    }
}

// Where the energy of bin k really is: frequency in bins (may be outside 0..n-1, wrap it) and time in samples. False when X_h is zero.
inline bool locate(size_t k, const float* hre, const float* him, const float* dre, const float* dim, const float* tre, const float* tim, size_t n,
                   float& fBins, float& tSamples) {
    const float p = hre[k] * hre[k] + him[k] * him[k];
    if (!(p > 0.f)) return false;
    const float inv = 1.0f / p;
    const float imq = (hre[k] * dim[k] - him[k] * dre[k]) * inv;   // Im(X_dh / X_h)
    const float ret = (hre[k] * tre[k] + him[k] * tim[k]) * inv;   // Re(X_th / X_h)
    fBins = (float)k - imq * ((float)n / 6.2831853f);
    tSamples = 0.5f * (float)(n - 1) + ret;
    return std::isfinite(fBins) && std::isfinite(tSamples);
}

// Adds the power of the block (hre/him: X_h, dre/dim: X_dh, tre/tim: X_th, all FFT order) to acc, moved to the reassigned bins
inline void accumulate(const float* hre, const float* him, const float* dre, const float* dim, const float* tre, const float* tim, size_t n,
                       float* acc) {
    double sum = 0;
    for (size_t k = 0; k < n; k++) sum += (double)hre[k] * hre[k] + (double)him[k] * him[k];
    const float limit = (float)(sum / (double)n) * kThreshold;
    const long nn = (long)n;
    for (size_t k = 0; k < n; k++) {
        const float p = hre[k] * hre[k] + him[k] * him[k];
        size_t to = k;
        float f, t;
        if (p > limit && locate(k, hre, him, dre, dim, tre, tim, n, f, t) && t >= 0.f && t < (float)n) {
            long r = std::lround(f) % nn; if (r < 0) r += nn;
            to = (size_t)r;
        }
        acc[to] += p;
    }
}

}}  // namespace dect2::reassign
