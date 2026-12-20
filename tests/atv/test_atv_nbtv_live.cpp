// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// Narrow band TV with a live picture, as an operator sends it: the transmit mode "hamtv" (narrow band TV on AM and FM, Down scan) with a
// camera-like moving picture (a bright top, near-black areas, large white areas, a band of text, fine detail, a slow pan) goes over the air
// with noise and a small carrier offset into the receiver's NBTV radio (AtvNbtvRadio, configured as the analog TV receiver configures it).
// Every picture after the lock is compared with the picture sent: each line (a column in Down scan) must be in its own place, with no strips
// of lines shifted against their neighbours (lines inserted or dropped), every picture must hold its own number of lines, the line sync must
// hold, and black and white must come out black and white. 300 lines at 12.5 pictures a second is the case an operator reported; 32, 60,
// 120 and 1000 lines guard the others.
#include "dect2/atv/atv_nbtv.h"
#include "dect2/dsp/gen_util.h"
#include "dect2/tx/tx.h"
#include "dect2/tx/tx_params.h"
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace dect2;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

namespace {

uint32_t hash32(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }

// The scene, 0 (black) .. 1 (white); u, v: across and down the camera picture; col: the camera's pixel column (fine detail per column).
// Bands from the top: a white ceiling, a row of fine detail, a textured middle with near-black objects, a black band, white text on black,
// a lower part with a large white area and a dark gradient.
float scene(double u, double v, int col) {
    const double PI2 = 6.283185307179586;
    if (v < 0.18) return 1.f;                                                     // large white area across the top
    if (v < 0.30) return (float)(0.15 + 0.7 * ((hash32((uint32_t)col * 2654435761u) >> 8) & 0xffff) / 65535.0);   // every column its own grey
    if (v < 0.47) {
        if (std::fmod(u * 2.3, 1.0) < 0.28) return 0.03f;                         // near-black objects
        return (float)std::min(1.0, std::max(0.0, 0.5 + 0.3 * std::sin(PI2 * (6.1 * u + 1.3 * std::sin(PI2 * 1.7 * v))) * std::cos(PI2 * (2.9 * v + 1.1 * u))));
    }
    if (v < 0.52) return 0.f;                                                     // black band
    if (v < 0.62) {                                                               // text: 5 x 7 cells of white strokes on black
        const int cx = (int)std::floor(u * 140), cy = (int)std::floor((v - 0.52) / 0.1 * 9) - 1;
        if (cy < 0 || cy >= 7 || cx % 6 == 5) return 0.f;
        return (hash32((uint32_t)(cx / 6) * 7919u + (uint32_t)cy * 104729u + (uint32_t)(cx % 6)) & 3) == 0 ? 1.f : 0.f;
    }
    if (std::fmod(u * 1.3, 1.0) > 0.55) return 1.f;                               // large white area below
    return (float)(0.02 + 0.25 * (v - 0.62) / 0.38 * (0.5 + 0.5 * std::sin(PI2 * 3.7 * u)));   // dark gradient
}

struct Image { int w = 0, h = 0; std::vector<float> y; };

struct Case { const char* name; int sig; int lines; double fps; double secs; double rate = 0; size_t chunk = 65536; };

struct Result {
    int pictures = 0, shiftedPics = 0, maxShifted = 0, maxStrips = 0, badLineCount = 0, lost = 0, flips = 0;
    double meanErr = 0, worstBlack = 0, worstWhite = 255, maxClip = 0;
};

Result run(const Case& z) {
    Result res;
    const TxModeSpec* m = txModeById("hamtv");
    CHECK(m, "the mode is in the transmit table");
    if (!m) return res;
    TxRequest r;
    r.modeId = "hamtv";
    r.audioSrc = 2; r.videoSrc = 2;
    // FM: a deviation of half the video bandwidth (the 5 kHz default suits 32 lines; 300 lines are nearly 1 MHz wide)
    const double devKhz = std::max(5.0, std::round(0.5 * nbtvMechanical(z.lines, z.fps).videoBwHz() / 1e3));
    txParamsApplyNumbers(txParams(*m, {}), {{"hamtv.signal", (double)z.sig}, {"hamtv.nbLines", (double)z.lines}, {"hamtv.nbFps", z.fps},
                                            {"hamtv.nbScan", 0}, {"hamtv.nbText", 0}, {"hamtv.nbDevKhz", devKhz}}, r);
    const NbtvFormat fmt = txNarrowTvFormat(r);
    auto images = std::make_shared<std::map<int64_t, Image>>();
    const double fps = fmt.frameHz;
    r.pullVideo = [images, fps](double t, int w, int h, float* y, float* u, float* v) {
        const double pan = 0.02 * t;                 // a slow pan: about one camera column a picture
        Image& im = (*images)[(int64_t)std::llround(t * fps)];
        im.w = w; im.h = h; im.y.resize((size_t)w * h);
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++) {
                const double uu = (i + 0.5) / w + pan;
                const float s = scene(uu, (j + 0.5) / h, (int)std::floor(uu * w));
                y[(size_t)j * w + i] = im.y[(size_t)j * w + i] = s;
                u[(size_t)j * w + i] = v[(size_t)j * w + i] = 0.f;
            }
        return true;
    };
    if (z.rate > 0) r.tune.sampleRate = z.rate;     // an SDR's own rate, not the one the generator would choose
    const double fs = txRequestRate(*m, r, {});
    std::string err;
    auto tx = makeTxGenerator(*m, r, fs, err);
    CHECK(tx, "%s: no generator: %s", z.name, err.c_str());
    if (!tx) return res;

    AtvNbtvRadio radio;
    NbtvRadioOpts o; o.mod = z.sig == 3 ? kNbtvFm : kNbtvAm; o.devHz = devKhz * 1e3;
    NbtvFormat rf = nbtvMechanical(z.lines, z.fps);   // as AtvReceiver::setNbtv makes it, Down scan
    rf.vertical = true;
    radio.configure(fs, rf, o);
    const int L = fmt.lines, along = fmt.alongLine();
    struct Pic { std::shared_ptr<const AtvFrame> fr; double t; uint64_t lines; };
    std::vector<Pic> pics;
    double tNow = 0;
    radio.decoder().frameReady = [&](std::shared_ptr<const AtvFrame> f) { pics.push_back({f, tNow, radio.decoder().status().lines}); };
    bool everLocked = false;
    radio.decoder().log = [&](const std::string& s) {
        if (s.find("line sync found") != std::string::npos) everLocked = true;
        else if (s.find("line sync lost") != std::string::npos) res.lost++;
        else if (s.find("trying the signal") != std::string::npos && everLocked) res.flips++;
    };

    // the air: a carrier offset and noise at 30 dB carrier to noise in twice the video bandwidth
    const double cfo = 1500, cnrDb = 30;
    std::mt19937 rng(12345);
    double ph = 0, sigma = -1;
    std::vector<cf32> x(z.chunk);
    const size_t total = (size_t)(z.secs * fs);
    for (size_t done = 0; done < total; done += x.size()) {
        tx->generate(x.data(), x.size());
        if (sigma < 0) {
            double p = 0;
            for (const cf32& c : x) p += std::norm(c);
            p /= (double)x.size();
            sigma = std::sqrt(p * std::pow(10.0, -cnrDb / 10) * fs / (2 * fmt.videoBwHz()) / 2);
        }
        for (cf32& c : x) { c *= cf32((float)std::cos(ph), (float)std::sin(ph)); ph += 2 * M_PI * cfo / fs; if (ph > M_PI) ph -= 2 * M_PI; }
        genutil::PortableNormal((float)sigma).add(x.data(), x.size(), rng);
        tNow = (double)(done + x.size()) / fs;
        radio.process(x.data(), x.size());
    }

    // ---- every picture after the first two is compared with the pictures sent just before it
    const size_t skip = 2;
    double errSum = 0; int errN = 0;
    for (size_t pi = skip; pi < pics.size(); pi++) {
        const AtvFrame& F = *pics[pi].fr;
        const int S = F.width / L;
        if (S < 1 || F.height < along * S) { CHECK(false, "%s: picture %d x %d", z.name, F.width, F.height); continue; }
        auto rx = [&](int li, int k) { return F.rgba[((size_t)(k * S + S / 2) * F.width + (size_t)(li * S + S / 2)) * 4] / 255.0; };
        // the sent value of line li at k along it (the generator crops the middle of the camera picture)
        auto sent = [&](const Image& im, int li, int k) {
            const int wc = std::min(im.w, std::max(1, (int)std::lround(im.h * fmt.aspect))), x0 = (im.w - wc) / 2;
            const int ix = std::min(wc - 1, std::max(0, (int)((li + 0.5) / L * wc))), iy = std::min(im.h - 1, std::max(0, (int)((k + 0.5) / along * im.h)));
            return (double)im.y[(size_t)iy * im.w + (size_t)(x0 + ix)];
        };
        const int k0 = (int)(0.03 * along), k1 = (int)(0.97 * along);
        auto colErr = [&](const Image& im, int li, int lj) {
            double e = 0; int n = 0;
            for (int k = k0; k < k1; k++, n++) e += std::fabs(rx(li, k) - sent(im, lj, k));
            return e / std::max(1, n);
        };
        // the picture sent: the one that fits best of those sent in the last few picture times
        const int64_t ft = (int64_t)std::floor(pics[pi].t * fps);
        const Image* best = nullptr; double bestE = 1e9; int64_t bestF = 0;
        for (int64_t fr = ft - 5; fr <= ft; fr++) {
            auto it = images->find(fr);
            if (it == images->end()) continue;
            double e = 0;
            for (int li = 1; li < L; li += std::max(1, L / 64)) e += colErr(it->second, li, li);
            if (e < bestE) { bestE = e; best = &it->second; bestF = fr; }
        }
        if (!best) { CHECK(false, "%s: picture %zu: the picture sent is no longer kept", z.name, pi); continue; }
        // each line: its own column, unless another line's column fits it much better (a line slipped)
        int shifted = 0, strips = 0, lastD = 0;
        const int range = std::min(L / 3, 64);
        double pe = 0;
        for (int li = 1; li < L; li++) {
            const double e0 = colErr(*best, li, li);
            pe += e0;
            int d = 0;
            if (e0 > 0.08) {
                double eb = e0;
                for (int dd = -range; dd <= range; dd++) {
                    const int lj = li + dd;
                    if (dd == 0 || lj < 1 || lj >= L) continue;
                    const double e = colErr(*best, li, lj);
                    if (e < eb) { eb = e; d = dd; }
                }
                if (eb > 0.6 * e0) d = 0;
            }
            if (d) shifted++;
            if (d != lastD && d) strips++;
            lastD = d;
        }
        pe /= (L - 1);
        errSum += pe; errN++;
        // levels: the white top and the black band; white where the scene is well below white (clipping)
        double white = 0, black = 0; int nw = 0, nb = 0, clip = 0, nc = 0;
        for (int li = 1; li < L; li++)
            for (int k = k0; k < k1; k++) {
                const double s = sent(*best, li, k), g = rx(li, k), v = (k + 0.5) / along;
                if (v > 0.04 && v < 0.15) { white += g; nw++; }
                if (v > 0.485 && v < 0.51) { black += g; nb++; }
                if (s < 0.6) { nc++; clip += g > 0.97 ? 1 : 0; }
            }
        white = 255 * white / std::max(1, nw); black = 255 * black / std::max(1, nb);
        const double clipShare = (double)clip / std::max(1, nc);
        const int linesIn = (int)(pics[pi].lines - pics[pi - 1].lines), lineSlip = linesIn - L;
        res.pictures++;
        if (shifted) res.shiftedPics++;
        res.maxShifted = std::max(res.maxShifted, shifted);
        res.maxStrips = std::max(res.maxStrips, strips);
        if (lineSlip) res.badLineCount++;
        res.worstBlack = std::max(res.worstBlack, black);
        res.worstWhite = std::min(res.worstWhite, white);
        res.maxClip = std::max(res.maxClip, clipShare);
        if (shifted || lineSlip || pi < skip + 2 || clipShare > 0.02 || black > 40 || white < 215)
            printf("  %s picture %zu at %.2f s (sent %lld): %d lines (%+d), %d lines shifted in %d strips, error %.3f, white %.0f, black %.0f, clipped %.1f %%\n",
                   z.name, pi, pics[pi].t, (long long)bestF, linesIn, lineSlip, shifted, strips, pe, white, black, 100 * clipShare);
    }
    res.meanErr = errN ? errSum / errN : 1;
    return res;
}

} // namespace

int main() {
    const Case cases[] = {
        {"300 lines AM", 2, 300, 12.5, 4},
        {"300 lines FM", 3, 300, 12.5, 4},
        {"32 lines AM", 2, 32, 12.5, 4},
        {"60 lines AM", 2, 60, 12.5, 4},
        {"120 lines FM", 3, 120, 12.5, 4},
        {"1000 lines AM", 2, 1000, 1, 5},
        {"300 lines AM 10 Msps", 2, 300, 12.5, 4, 10e6, 65536},
        {"300 lines FM 10 Msps", 3, 300, 12.5, 4, 10e6, 65536},
        {"300 lines AM 20 Msps", 2, 300, 12.5, 4, 20e6, 65536},
        {"300 lines AM 4k blocks", 2, 300, 12.5, 4, 0, 4096},
        {"300 lines AM 10 Msps 8k blocks", 2, 300, 12.5, 4, 10e6, 8192},
    };
    for (const Case& z : cases) {
        const Result r = run(z);
        printf("%s: %d pictures compared; %d with shifted lines (at most %d lines in %d strips), %d with a wrong line count; sync lost %d times, "
               "turned over %d times after the lock; error %.3f; white %.0f, black %.0f, clipped to white %.1f %%\n",
               z.name, r.pictures, r.shiftedPics, r.maxShifted, r.maxStrips, r.badLineCount, r.lost, r.flips, r.meanErr, r.worstWhite, r.worstBlack, 100 * r.maxClip);
        const int want = (int)(z.secs * z.fps) - 4;
        CHECK(r.pictures >= want, "%s: only %d pictures after the lock (want %d)", z.name, r.pictures, want);
        CHECK(r.shiftedPics == 0, "%s: %d pictures have lines shifted (at most %d lines, %d strips)", z.name, r.shiftedPics, r.maxShifted, r.maxStrips);
        CHECK(r.badLineCount == 0, "%s: %d pictures have lines inserted or dropped", z.name, r.badLineCount);
        CHECK(r.lost == 0 && r.flips == 0, "%s: the line sync was lost %d times, the signal turned over %d times", z.name, r.lost, r.flips);
        CHECK(r.worstWhite > 215 && r.worstBlack < 40, "%s: white %.0f, black %.0f", z.name, r.worstWhite, r.worstBlack);
        CHECK(r.maxClip < 0.02, "%s: %.1f %% of the picture below white came out white", z.name, 100 * r.maxClip);
        CHECK(r.meanErr < 0.08, "%s: the picture differs from the one sent by %.3f on average", z.name, r.meanErr);
    }
    printf(fails ? "atv_nbtv_live: %d FAILED\n" : "atv_nbtv_live ok\n", fails);
    return fails ? 1 : 0;
}
