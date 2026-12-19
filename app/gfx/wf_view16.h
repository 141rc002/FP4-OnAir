// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The pixel-exact waterfall view (as plt::WfView::updateExact) from the 16-bit history (wf_fine.h): each pixel column the level between
// the history columns around it when zoomed in, the peak of those under it when zoomed out, coloured through the 4096-entry table with an
// ordered dither that moves with the picture (no colour bands). The history keeps its own row count (a row per screen pixel); rows the
// zoom history has (8-bit, its own ring) are widened to 16 bits. Pure (no ImGui, no GPU): tested in tests/app/test_wf_fine.cpp.
#pragma once
#include "wf_fine.h"
#include "wf_view.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace plt {

// The 16-bit history: H rows of W levels over [lo, hi) MHz, the newest at row wr, older ones at wr+1 ... wrapping; have rows there.
struct WfSrc16 {
    const uint16_t* lv = nullptr;
    int W = 0, H = 0, wr = 0, have = 0;
    double lo = 0, hi = 0;
};
// The zoom history's ring (8-bit rows, WfSrc) with its own row count, newest ring row and rows there.
struct WfDet {
    const WfSrc* src = nullptr;
    int H = 0, wr = 0, have = 0;
};

struct WfView16 {
    static constexpr bool exact = true;   // always the pixels over [vLo, vHi] (spaint::wfImage)
    int c0 = 0, c1 = 0, cols = 0, k = 0, ring = 0, stride = 0, rowsAlloc = 0;
    long long newest = -1, lastR = -1;
    int lutGen = -1, mode = 0, builtMode = 0, mW = 0, mH = 0, detGen = -1;
    bool detOn = false;
    double vLo = 0, vHi = 0, mLo = 0, mHi = 0;
    std::vector<uint32_t> px;   // rowsAlloc rows of stride colours (ring groups and a copy of group row 0 below, as WfView)
    std::vector<uint16_t> acc, lp, rowA, rowB, rowN, rowO;

    void invalidate() { newest = -1; }
    static int ringFor(int k, int H) { return WfView::ringFor(k, H); }
    int rowOf(long long g) const { return ring - 1 - (int)(g % ring); }

    // The view [visLo, visHi] over ncols pixels in groups of nk rows from main (and det where it has the row and the view is inside its
    // band); R: the newest row's number. full: every row of px changed (upload stride x rowsAlloc); else dirty lists the rows that did.
    bool update(const WfSrc16& main, const WfDet& det, long long R, const wfine::Lut16& lut, int gen, double visLo, double visHi, int ncols, int nk,
                bool& full, std::vector<int>& dirty) {
        dirty.clear(); full = false;
        if (!main.lv || main.W < 1 || main.H < 1 || !lut.ready() || !(visHi > visLo) || ncols < 1 || R < 0) return false;
        nk = std::max(1, std::min(main.H, nk));
        const WfSrc* d = det.src;
        const bool dOn = d && d->lv && d->ok && d->W > 0 && det.H > 0 && visLo >= d->useLo && visHi <= d->useHi;
        const long long gN = R / nk;
        const bool same = visLo == vLo && visHi == vHi && ncols == cols && nk == k && gen == lutGen && mode == builtMode && newest >= 0
                          && dOn == detOn && (!dOn || d->gen == detGen) && main.W == mW && main.H == mH && main.lo == mLo && main.hi == mHi;
        const WfDet* dp = dOn ? &det : nullptr;
        if (!same || gN - newest >= ring) {
            vLo = visLo; vHi = visHi; cols = ncols; k = nk; ring = ringFor(k, main.H); lutGen = gen; builtMode = mode;
            detOn = dOn; detGen = dOn ? d->gen : -1; mW = main.W; mH = main.H; mLo = main.lo; mHi = main.hi;
            c0 = 0; c1 = main.W;
            stride = cols + 1; rowsAlloc = ring + 1;   // the texture is made ring + 1 rows tall (Waterfall::viewImg16)
            px.assign((size_t)rowsAlloc * stride, 0xFF000000u);
            for (long long g = std::max(0LL, gN - ring + 1); g <= gN; g++) build(main, dp, R, lut, g);
            newest = gN; lastR = R; full = true;
            return true;
        }
        if (R == lastR) return false;
        for (long long g = (mode & WfView::LowPass) && newest > 0 && gN - (newest - 1) < ring ? newest - 1 : newest; g <= gN; g++) {
            build(main, dp, R, lut, g); dirty.push_back(rowOf(g));
            if (rowOf(g) == 0) dirty.push_back(ring);
        }
        if (const long long g0 = gN - ring + 1; g0 >= 0 && g0 < newest) {
            build(main, dp, R, lut, g0); dirty.push_back(rowOf(g0));
            if (rowOf(g0) == 0) dirty.push_back(ring);
        }
        newest = gN; lastR = R;
        return true;
    }

    // row r (counted from the first) as pixel levels into out; false when the history does not have it
    bool pixRow(const WfSrc16& main, const WfDet* det, long long R, long long r, std::vector<uint16_t>& out) {
        if (r < 0 || r > R || R - r >= main.have) return false;
        out.resize((size_t)cols);
        if (det && R - r < det->have) {
            const size_t di = (size_t)((det->wr + (R - r)) % det->H);
            const WfSrc& s = *det->src;
            if (s.ok[di]) {   // the zoom row, its 8-bit levels widened (x257: 255 is 65535)
                rowA.resize((size_t)s.W);
                const uint8_t* l = s.lv + di * (size_t)s.W;
                for (int c = 0; c < s.W; c++) rowA[(size_t)c] = (uint16_t)(l[c] * 257);
                wfine::pixelLevels16(rowA.data(), s.W, s.lo, s.hi, vLo, vHi, cols, out.data(), 0);
                return true;
            }
        }
        const size_t ri = (size_t)((main.wr + (R - r)) % main.H);
        wfine::pixelLevels16(main.lv + ri * (size_t)main.W, main.W, main.lo, main.hi, vLo, vHi, cols, out.data(), 0);
        return true;
    }

private:
    void build(const WfSrc16& main, const WfDet* det, long long R, const wfine::Lut16& lut, long long g) {
        acc.assign((size_t)cols, 0);
        bool any = false;
        for (long long r = g * k; r < (g + 1) * k; r++) {
            if (!pixRow(main, det, R, r, rowB)) continue;
            const uint16_t* s = rowB.data();
            if (mode & WfView::LowPass) {   // the row with its neighbours, down and across, on the pixel rows
                const bool hn = pixRow(main, det, R, r + 1, rowN), ho = pixRow(main, det, R, r - 1, rowO);
                lp.resize((size_t)cols);
                wfine::lowpassRow16(hn ? rowN.data() : nullptr, s, ho ? rowO.data() : nullptr, cols, lp.data());
                s = lp.data();
            }
            for (int c = 0; c < cols; c++) acc[(size_t)c] = std::max(acc[(size_t)c], s[c]);
            any = true;
        }
        uint32_t* o = px.data() + (size_t)rowOf(g) * stride;
        if (!any) std::fill(o, o + stride, 0xFF000000u);
        else {
            const int y = (int)(g & 3);   // the dither row goes with the group, so it slides with the picture
            for (int x = 0; x < cols; x++) o[x] = lut.color(acc[(size_t)x], x, y);
            o[cols] = o[cols - 1];
        }
        if (rowOf(g) == 0) std::copy(o, o + stride, px.data() + (size_t)ring * stride);
    }
};

} // namespace plt
