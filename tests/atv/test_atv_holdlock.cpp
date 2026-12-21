// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors
// Analog TV keeps its lock: amateur TV (FM-ATV, AM-TV) and broadcast PAL from the transmit modes into the receiver for 40 seconds, with what a
// real radio adds (a carrier offset, a clock error, noise). Once the picture is locked it must stay locked: a user reported a picture that syncs,
// then loses sync after about 10 seconds and does not come back. The automatic gain, once settled, tries a neighbouring gain after 6, 12, 24 s
// (each one a level step the receiver hears), so the "probe" cases step the level the same way. Every change of state is printed with its time.
#include "dect2/atv/atv_rx.h"
#include "dect2/tx/tx.h"
#include "dect2/tx/tx_params.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>
using namespace dect2;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

struct Case {
    const char* name;
    const char* mode;                         // transmit mode id
    std::map<std::string, double> opt;        // its settings
    double rate;                              // sample rate
    double offsetHz, ppm, snrDb;              // what the radio adds
    std::function<void(AtvReceiver&)> setup;
    std::vector<std::pair<double, double>> steps = {};   // at this time (s) the radio's gain becomes this many dB (a step, as the gain loop makes)
};

static void run(const Case& c, double secs) {
    const TxModeSpec* m = txModeById(c.mode);
    CHECK(m, "%s: no transmit mode %s", c.name, c.mode);
    if (!m) return;
    TxRequest r;
    r.modeId = c.mode;
    r.audioSrc = 2; r.synth.modeOpt[3] = 4;   // a continuous 1 kHz tone
    txParamsApplyNumbers(txParams(*m, {}), c.opt, r);
    std::string err;
    // the clock error: the transmitter runs at rate * (1 + ppm), the receiver believes it is at rate
    auto tx = makeTxGenerator(*m, r, c.rate * (1 + c.ppm * 1e-6), err);
    CHECK(tx, "%s: no generator: %s", c.name, err.c_str());
    if (!tx) return;
    AtvReceiver rx;
    rx.setSilent(true);
    c.setup(rx);
    rx.configure(c.rate);
    std::vector<cf32> x(65536);
    std::mt19937 rng(11);
    double sigPow = 0; size_t sigN = 0;
    std::normal_distribution<float> nd(0, 1);
    double ph = 0;
    const double w = 2 * M_PI * c.offsetHz / c.rate;
    uint64_t tseq = 0;
    int last = -1;
    double lockedAt = -1, lostAt = -1, lostFor = 0;
    int drops = 0;
    for (size_t done = 0; done < (size_t)(secs * c.rate); done += x.size()) {
        tx->generate(x.data(), x.size());
        if (sigN < 4) { for (auto& v : x) sigPow += std::norm(v); sigN++; }
        const float sd = (float)std::sqrt(sigPow / (sigN * x.size()) * std::pow(10.0, -c.snrDb / 10) / 2);
        for (auto& v : x) {
            v = v * cf32((float)std::cos(ph), (float)std::sin(ph)) + cf32(sd * nd(rng), sd * nd(rng));
            ph = std::fmod(ph + w, 2 * M_PI);
        }
        {
            const double tNow = (double)done / c.rate;
            double db = 0;
            for (const auto& st : c.steps) if (tNow >= st.first) db = st.second;
            if (db != 0) { const float g = (float)std::pow(10.0, db / 20); for (auto& v : x) v *= g; }
        }
        rx.feed(x.data(), x.size());
        AtvTelemetry t;
        if (!rx.telemetry(t, tseq)) continue;
        tseq = t.seq;
        const double now = (double)(done + x.size()) / c.rate;
        if (t.state != last) {
            printf("  %-24s t=%6.2f s  state %d (lines %d, line lock %s, sync detector %s)\n", c.name, now, t.state, t.lines,
                   t.state >= 1 ? "yes" : "no", t.syncDetector ? "on" : "off");
            if (t.state == 2 && lockedAt < 0) lockedAt = now;
            if (lockedAt >= 0 && last == 2 && t.state < 2) { drops++; lostAt = now; }
            if (lostAt >= 0 && t.state == 2 && last < 2) { lostFor += now - lostAt; lostAt = -1; }
            last = t.state;
        }
    }
    if (lostAt >= 0) lostFor += secs - lostAt;
    printf("%-24s locked at %.2f s, %d drops, %.2f s without a picture after the lock\n", c.name, lockedAt, drops, lostFor);
    CHECK(lockedAt >= 0 && lockedAt < 5, "%s: no lock within 5 s (at %.2f s)", c.name, lockedAt);
    CHECK(drops == 0, "%s: the lock was lost %d times after it was found (%.2f s without a picture)", c.name, drops, lostFor);
}

int main() {
    const double secs = 40;
    const auto fm = [](AtvReceiver& rx) { rx.setModulation(1); rx.setFmEmphasis(1); rx.setFmSound(-1); };
    const auto none = [](AtvReceiver&) {};
    const Case cases[] = {
        { "FM-ATV clean",          "hamtv", {{"atv.pattern", 1}},                         20e6,     0,  0, 60, fm },
        { "FM-ATV radio",          "hamtv", {{"atv.pattern", 1}},                         20e6, 35e3, 12, 25, fm },
        { "AM-TV clean",           "hamtv", {{"atv.pattern", 1}, {"hamtv.signal", 1}},    10e6,     0,  0, 60, none },
        { "AM-TV radio",           "hamtv", {{"atv.pattern", 1}, {"hamtv.signal", 1}},    10e6, 35e3, 12, 30, none },
        // the gain loop's probes: a step to a neighbour gain, held about a second, then back (or kept), at 6, 12 and 24 s
        { "AM-TV gain probes",     "hamtv", {{"atv.pattern", 1}, {"hamtv.signal", 1}},    10e6, 35e3, 12, 30, none,
          {{6, 6}, {7, 0}, {12, -6}, {13, 0}, {24, 6}, {25, 6}, {30, -12}} },
        { "FM-ATV gain probes",    "hamtv", {{"atv.pattern", 1}},                         20e6, 35e3, 12, 25, fm,
          {{6, 6}, {7, 0}, {12, -6}, {13, 0}, {24, 6}, {25, 6}, {30, -12}} },
    };
    for (const Case& c : cases) run(c, secs);
    printf(fails ? "atv holdlock: %d FAILED\n" : "atv holdlock: all passed\n", fails);
    return fails ? 1 : 0;
}
