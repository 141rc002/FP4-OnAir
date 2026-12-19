// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// Spectral reassignment (dsp/reassign.h): a tone between bins is put within 0.1 bin of its frequency, an impulse is placed in time within
// half a sample, the total power stays the same; and the analyser with it on gives a narrower tone. Prints the cost a display frame.
#include "dect2/dsp/reassign.h"
#include "dect2/dsp/dsp_compat.h"
#include "dect2/dsp/spectrum.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
using namespace dect2;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

struct Three { std::vector<float> hr, hi, dr, di, tr, ti; };
static Three transform(const std::vector<cf32>& x, int log2n) {
    const size_t n = x.size();
    std::vector<float> w(n), dw(n), tw(n);
    hannWindowNorm(w.data(), (int)n);
    reassign::makeWindows(w.data(), (int)n, dw.data(), tw.data());
    Three t;
    auto one = [&](const std::vector<float>& win, std::vector<float>& re, std::vector<float>& im) {
        re.resize(n); im.resize(n);
        for (size_t i = 0; i < n; i++) { re[i] = x[i].real() * win[i]; im[i] = x[i].imag() * win[i]; }
        fftSplit(re.data(), im.data(), log2n, false);
    };
    one(w, t.hr, t.hi); one(dw, t.dr, t.di); one(tw, t.tr, t.ti);
    return t;
}

int main() {
    const size_t N = 2048; const int L = 11;
    // tone at 100.37 bins (and a negative one, to cover the wrap)
    for (double fb : {100.37, 1500.81, 0.2}) {
        std::vector<cf32> x(N);
        for (size_t i = 0; i < N; i++) { const double ph = 2 * M_PI * fb * (double)i / (double)N; x[i] = cf32((float)std::cos(ph), (float)std::sin(ph)); }
        Three t = transform(x, L);
        std::vector<float> acc(N, 0.f);
        reassign::accumulate(t.hr.data(), t.hi.data(), t.dr.data(), t.di.data(), t.tr.data(), t.ti.data(), N, acc.data());
        size_t pk = 0; for (size_t k = 1; k < N; k++) if (acc[k] > acc[pk]) pk = k;
        // the estimate on the strongest input bin and its neighbours (wrapped to the nearest copy of the true frequency)
        size_t sk = 0; for (size_t k = 1; k < N; k++) if (t.hr[k] * t.hr[k] + t.hi[k] * t.hi[k] > t.hr[sk] * t.hr[sk] + t.hi[sk] * t.hi[sk]) sk = k;
        double worst = 0;
        for (long d = -1; d <= 1; d++) {
            const size_t k = (size_t)(((long)sk + d + (long)N) % (long)N); float f, tt;
            CHECK(reassign::locate(k, t.hr.data(), t.hi.data(), t.dr.data(), t.di.data(), t.tr.data(), t.ti.data(), N, f, tt), "locate");
            double e = std::fmod((double)f - fb, (double)N); if (e > N / 2) e -= N; if (e < -(double)N / 2) e += N;
            worst = std::max(worst, std::fabs(e));
        }
        printf("tone %.2f: worst estimate error %.4f bins, power lands in bin %zu\n", fb, worst, pk);
        CHECK(worst < 0.1, "tone %.2f estimate off by %.3f", fb, worst);
        CHECK(std::fabs((double)pk - std::round(fb)) < 0.5 || (size_t)std::lround(fb) % N == pk, "power in bin %zu not at %.2f", pk, fb);
        double p0 = 0, p1 = 0; for (size_t k = 0; k < N; k++) { p0 += (double)t.hr[k] * t.hr[k] + (double)t.hi[k] * t.hi[k]; p1 += acc[k]; }
        CHECK(std::fabs(p1 / p0 - 1) < 0.01, "power %.4f", p1 / p0);
    }
    // impulse at sample 700: t_hat = c + Re(X_th / X_h) on its strongest bin
    {
        std::vector<cf32> x(N, cf32(0.f, 0.f)); x[700] = cf32(1.f, 0.f);
        Three t = transform(x, L);
        double worst = 0;
        for (size_t k = 0; k < N; k += 37) {
            const float p = t.hr[k] * t.hr[k] + t.hi[k] * t.hi[k];
            const float ret = (t.hr[k] * t.tr[k] + t.hi[k] * t.ti[k]) / p;
            worst = std::max(worst, std::fabs((double)(0.5 * (N - 1) + ret) - 700.0));
        }
        printf("impulse: worst t error %.4f samples\n", worst);
        CHECK(worst < 0.5, "impulse time error %.3f", worst);
    }
    // noise + tones: power conserved, nothing lost or made
    {
        std::mt19937 rng(3); std::normal_distribution<float> g(0.f, 1.f);
        std::vector<cf32> x(N);
        for (size_t i = 0; i < N; i++) { const double ph = 2 * M_PI * 333.3 * (double)i / (double)N; x[i] = cf32(g(rng) * 0.3f + 2.f * (float)std::cos(ph), g(rng) * 0.3f + 2.f * (float)std::sin(ph)); }
        Three t = transform(x, L);
        std::vector<float> acc(N, 0.f);
        reassign::accumulate(t.hr.data(), t.hi.data(), t.dr.data(), t.di.data(), t.tr.data(), t.ti.data(), N, acc.data());
        double p0 = 0, p1 = 0; for (size_t k = 0; k < N; k++) { p0 += (double)t.hr[k] * t.hr[k] + (double)t.hi[k] * t.hi[k]; p1 += acc[k]; }
        CHECK(std::fabs(p1 / p0 - 1) < 0.01, "noisy power %.4f", p1 / p0);
    }
    // the analyser: a tone between bins is narrower with it on; cost a display frame at 8192 points
    {
        const size_t M = 8192; const double fb = 1000.5;
        std::mt19937 rng(5); std::normal_distribution<float> g(0.f, 1.f);
        std::vector<cf32> x(M * 8);
        for (size_t i = 0; i < x.size(); i++) { const double ph = 2 * M_PI * fb * (double)i / (double)M; x[i] = cf32(0.5f * (float)std::cos(ph) + 0.01f * g(rng), 0.5f * (float)std::sin(ph) + 0.01f * g(rng)); }
        double ms[2] = {0, 0}, width[2] = {0, 0};
        for (int on = 0; on < 2; on++) {
            SpectrumAnalyzer a(M); a.setReassign(on != 0);
            const int frames = 60; SpectrumFrame f; double tot = 0;
            for (int r = 0; r < frames; r++) {
                const auto t0 = std::chrono::steady_clock::now();
                a.feed(x.data(), M * SpectrumAnalyzer::kDefaultBlocks);
                const bool ok = a.takeFrame(f);
                tot += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                CHECK(ok, "no frame");
            }
            ms[on] = tot / frames;
            // bins within 20 dB of the peak
            float mx = -1e9f; for (float v : f.dbfs) mx = std::max(mx, v);
            int c = 0; for (float v : f.dbfs) c += v > mx - 20.f;
            width[on] = c;
        }
        printf("tone width within 20 dB of the peak: %.0f bins off, %.0f bins on\n", width[0], width[1]);
        printf("ms per display frame at 8192 points (%zu blocks): off %.3f, on %.3f\n", SpectrumAnalyzer::kDefaultBlocks, ms[0], ms[1]);
        CHECK(width[1] <= width[0], "tone not narrower");
    }
    printf(fails ? "FAIL\n" : "OK\n");
    return fails ? 1 : 0;
}
