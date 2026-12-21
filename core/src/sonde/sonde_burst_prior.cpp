// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// Burst and fall-rate priors: see sonde_burst_prior.h.
#include "dect2/sonde/sonde_burst_prior.h"
#include <algorithm>
#include <cmath>

namespace dect2 {
namespace sondepred {

namespace {
double quantile(const std::vector<float>& s, double q) {   // s sorted, non-empty; linear between neighbours
    const double x = q * (double)(s.size() - 1);
    const size_t i = (size_t)x;
    const double u = x - (double)i;
    return i + 1 < s.size() ? s[i] + u * (s[i + 1] - s[i]) : s[i];
}
}  // namespace

void medianSigma(std::vector<float> v, double& med, double& sig) {
    med = 0; sig = 0;
    if (v.empty()) return;
    std::sort(v.begin(), v.end());
    med = quantile(v, 0.5);
    sig = (quantile(v, 0.75) - quantile(v, 0.25)) / 1.349;
}

BurstPrior burstPrior(int burstKillS, double nowUnix, double altM, double climbMs, const SondeSite* site, double settingsBurstM, double settingsK) {
    BurstPrior p;
    p.burstM = settingsBurstM; p.K = settingsK;
    double med, sig;
    if (site) {
        if (site->burstsM.size() >= 3) {
            medianSigma(site->burstsM, med, sig);
            p.burstM = med; p.burstSigM = std::max(500.0, sig); p.from = "site";
        }
        if (site->fallK.size() >= 3) {
            medianSigma(site->fallK, med, sig);
            p.K = med; p.kSigRel = med > 0 ? std::max(0.05, sig / med) : 0.15;
        }
        if (site->climbMs.size() >= 3) {
            medianSigma(site->climbMs, med, sig);
            p.climbMs = med;
        }
    }
    if (burstKillS >= 0) {
        p.killUnix = nowUnix + burstKillS;
        const double c = p.climbMs > 0 ? p.climbMs : (climbMs > 0 ? climbMs : 5.0);
        const double cap = altM + c * burstKillS;
        if (cap < p.burstM) { p.burstM = cap; p.from = "timer"; }
    }
    return p;
}

}  // namespace sondepred
}  // namespace dect2
