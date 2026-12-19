// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The waterfall's fine levels: 16-bit levels instead of 256 steps, a colour table of 4096 entries kept with 8 fractional bits per channel
// and an ordered dither to 8-bit colour (no bands across a smooth gradient), pixel columns that interpolate between history columns when
// zoomed in, and the number of rows a history of a given width may keep. Pure: no ImGui, no GPU; tested in tests/app/test_wf_fine.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace wfine {

constexpr int kMaxLevel = 65535;

// One spectrum row of n bins onto C columns as levels 0..65535 over [minDb, maxDb]: each column the highest bin it covers (as
// spipe::levelsRow, 256 times finer).
inline void levelsRow16(const float* d, size_t n, int C, float minDb, float maxDb, uint16_t* l) {
    if (!d || n == 0 || C < 1) return;
    const float inv = 65535.f / std::max(1.f, maxDb - minDb);
    for (int x = 0; x < C; x++) {
        const size_t a = (size_t)x * n / (size_t)C, b = std::max(a + 1, (size_t)(x + 1) * n / (size_t)C);
        float m = d[std::min(a, n - 1)];
        for (size_t k = a + 1; k < b && k < n; k++) m = std::max(m, d[k]);
        const float v = (m - minDb) * inv;
        l[x] = (uint16_t)(v <= 0.f || !(v == v) ? 0 : v >= 65535.f ? 65535 : (int)(v + 0.5f));
    }
}

// The level back to dB (the hover readout).
inline double levelDb(uint16_t l, float minDb, float maxDb) { return minDb + l / 65535.0 * (maxDb - minDb); }

// Rows a history of `cols` columns keeps: as many as `budgetBytes` of 16-bit levels hold, never fewer than minRows nor more than maxRows.
inline int rowsFor(int cols, size_t budgetBytes, int minRows, int maxRows) {
    if (cols < 1) return minRows;
    const size_t r = budgetBytes / ((size_t)cols * sizeof(uint16_t));
    return (int)std::max<size_t>((size_t)minRows, std::min<size_t>((size_t)maxRows, r));
}

// The 4x4 ordered dither threshold (0..255) of pixel (x, y).
inline int bayer(int x, int y) {
    static const uint8_t m[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    return m[((y & 3) << 2) | (x & 3)] * 16 + 8;
}

// The colour table: kN entries over the level range, each channel in 8.8 fixed point. Made from the 8-bit table (lut8, 256 entries, the
// map with brightness, contrast, gamma and colour intensity already applied) by interpolating between its entries, so changing a control
// rebuilds this table, never the history.
struct Lut16 {
    static constexpr int kN = 4096;
    std::vector<uint16_t> r, g, b;
    void build(const uint32_t* lut8) {
        r.resize(kN); g.resize(kN); b.resize(kN);
        for (int i = 0; i < kN; i++) {
            const double f = (double)i * 255.0 / (kN - 1);
            const int i0 = std::min(254, (int)f);
            const double t = f - i0;
            const uint32_t c0 = lut8[i0], c1 = lut8[i0 + 1];
            auto ch = [&](int s) { return (uint16_t)std::lround(((1 - t) * ((c0 >> s) & 0xFF) + t * ((c1 >> s) & 0xFF)) * 256.0); };
            r[(size_t)i] = ch(0); g[(size_t)i] = ch(8); b[(size_t)i] = ch(16);
        }
    }
    bool ready() const { return (int)r.size() == kN; }
    // the colour of level l at pixel (x, y): the fixed-point channel plus the dither threshold, truncated to 8 bits
    uint32_t color(uint16_t l, int x, int y) const {
        const size_t i = (size_t)(l >> 4);
        const int d = bayer(x, y);
        auto q = [&](uint16_t v) { return (uint32_t)std::min(255, (v + d) >> 8); };
        return 0xFF000000u | q(r[i]) | (q(g[i]) << 8) | (q(b[i]) << 16);
    }
};

// One row of 16-bit levels (cols columns over [rowLo, rowHi)) onto px pixels showing [visLo, visHi). Where the columns are narrower than
// the pixels each pixel is the highest of the columns whose centre falls in it (a one-bin carrier is never lost); where they are wider the
// level is interpolated between the two column centres around the pixel centre (no stair steps when zoomed in). Pixels outside get fill.
inline int pixelLevels16(const uint16_t* row, int cols, double rowLo, double rowHi, double visLo, double visHi, int px, uint16_t* out, uint16_t fill) {
    if (px < 1) return 0;
    if (!row || cols < 1 || !(rowHi > rowLo) || !(visHi > visLo)) { std::fill(out, out + px, fill); return 0; }
    const double cw = (rowHi - rowLo) / cols, pw = (visHi - visLo) / px;
    int set = 0;
    if (cw >= pw) {
        for (int x = 0; x < px; x++) {
            const double u = (visLo + (x + 0.5) * pw - rowLo) / cw;   // in columns
            if (u < 0 || u >= cols) { out[x] = fill; continue; }
            const double f = u - 0.5;
            const int i = std::max(0, std::min(cols - 1, (int)std::floor(f))), j = std::min(cols - 1, i + 1);
            const double t = std::min(1.0, std::max(0.0, f - i));
            out[x] = (uint16_t)std::lround(row[i] + (row[j] - (double)row[i]) * t);
            set++;
        }
        return set;
    }
    for (int x = 0; x < px; x++) {
        const double a = (visLo + x * pw - rowLo) / cw - 0.5, b = (visLo + (x + 1) * pw - rowLo) / cw - 0.5;
        long c0 = (long)std::ceil(a - 1e-9), c1 = (long)std::ceil(b - 1e-9) - 1;
        c0 = std::max(0L, c0); c1 = std::min((long)cols - 1, c1);
        if (c1 < c0) { out[x] = fill; continue; }
        uint16_t m = row[c0];
        for (long c = c0 + 1; c <= c1; c++) m = std::max(m, row[c]);
        out[x] = m; set++;
    }
    return set;
}

// The 16-bit history's row count for a plot fb pixels tall: a row per pixel, never fewer than minRows, and no more than 32 MiB of levels
// hold at `cols` columns (8192 columns: 2048 rows; 65536 columns: the minimum, 512 rows, 64 MiB).
constexpr size_t kHistBudget = (size_t)32 << 20;
inline int historyRows(int cols, int fbPixels, int minRows) { return rowsFor(cols, kHistBudget, minRows, std::max(minRows, fbPixels)); }

// One row moved by s columns (out[x] = in[x - s]); what comes in is fill (as specaxis::shiftRow, for 16-bit levels).
inline void shiftRow16(uint16_t* r, int cols, int s, uint16_t fill) {
    if (s == 0 || cols < 1) return;
    if (s >= cols || s <= -cols) { std::fill(r, r + cols, fill); return; }
    if (s > 0) { std::memmove(r + s, r, (size_t)(cols - s) * sizeof(uint16_t)); std::fill(r, r + s, fill); }
    else { std::memmove(r, r - s, (size_t)(cols + s) * sizeof(uint16_t)); std::fill(r + cols + s, r + cols, fill); }
}

// A ring of srcH rows (the newest at srcWr, older ones below it, wrapping) into a new ring of dstH rows with the newest at row 0: the newest
// min(have, dstH) rows are kept, the rest of dst is zero. Returns the rows kept.
inline int keepNewest(const uint16_t* src, int cols, int srcH, int srcWr, int have, uint16_t* dst, int dstH) {
    const int n = std::max(0, std::min(std::min(have, srcH), dstH));
    for (int a = 0; a < n; a++) std::memcpy(dst + (size_t)a * cols, src + (size_t)((srcWr + a) % srcH) * cols, (size_t)cols * sizeof(uint16_t));
    std::fill(dst + (size_t)n * cols, dst + (size_t)dstH * cols, (uint16_t)0);
    return n;
}

// The view's low-pass on 16-bit levels (as slook::lowpassRow): one row from itself and its newer and older neighbours (null: not there,
// the row itself) [1 2 1] / 4 down, then [1 2 1] / 4 across.
inline void lowpassRow16(const uint16_t* newer, const uint16_t* cur, const uint16_t* older, int n, uint16_t* out) {
    if (n < 1) return;
    std::vector<int> v((size_t)n);
    for (int i = 0; i < n; i++) v[(size_t)i] = (newer ? newer[i] : cur[i]) + 2 * cur[i] + (older ? older[i] : cur[i]);   // x4
    if (n == 1) { out[0] = (uint16_t)((v[0] + 2) / 4); return; }
    for (int i = 0; i < n; i++) {
        const int l = v[(size_t)(i > 0 ? i - 1 : i)], r = v[(size_t)(i + 1 < n ? i + 1 : i)];
        out[i] = (uint16_t)std::min(kMaxLevel, (l + 2 * v[(size_t)i] + r + 8) / 16);
    }
}

} // namespace wfine
