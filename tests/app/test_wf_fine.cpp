// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The waterfall's fine levels (app/gfx/wf_fine.h): 16-bit levels, the dithered colour table, interpolated pixel columns, the row budget.
#include "../../app/gfx/wf_fine.h"
#include "../../app/gfx/wf_view16.h"
#include <cstdio>
#include <set>
#include <vector>

static int fails = 0;
static void check(bool ok, const char* w) { if (!ok) { printf("FAIL: %s\n", w); fails++; } }

int main() {
    // a smooth ramp over the range: far more than 256 distinct levels
    {
        const int n = 4096;
        std::vector<float> d(n);
        for (int i = 0; i < n; i++) d[(size_t)i] = -100.f + 60.f * i / (n - 1);
        std::vector<uint16_t> l(n);
        wfine::levelsRow16(d.data(), n, n, -100.f, -40.f, l.data());
        std::set<uint16_t> s(l.begin(), l.end());
        check(s.size() > 4000, "a ramp keeps more than 4000 distinct levels");
        check(l[0] == 0 && l[n - 1] == 65535, "the ends of the range");
        check(std::abs(wfine::levelDb(l[2048], -100.f, -40.f) - d[2048]) < 0.01, "a level reads back to its dB within 0.01 dB");
        // the peak per column is kept: one hot bin among 8 per column
        std::vector<float> e(64, -100.f); e[37] = -40.f;
        std::vector<uint16_t> c(8);
        wfine::levelsRow16(e.data(), 64, 8, -100.f, -40.f, c.data());
        check(c[4] == 65535 && c[3] == 0 && c[5] == 0, "the highest bin of a column");
    }
    // the dithered colour table: a grey ramp, each level averaged over a 4x4 dither cell, gives more than 256 distinct shades
    {
        uint32_t lut8[256];
        for (int i = 0; i < 256; i++) lut8[i] = 0xFF000000u | (uint32_t)i | ((uint32_t)i << 8) | ((uint32_t)i << 16);
        wfine::Lut16 t;
        t.build(lut8);
        check(t.ready(), "the table is built");
        std::set<int> shades;
        for (int lv = 0; lv <= 65535; lv += 16) {
            int sum = 0;
            for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) sum += (int)(t.color((uint16_t)lv, x, y) & 0xFF);
            shades.insert(sum);
        }
        check(shades.size() > 256 * 8, "the dithered ramp shows far more than 256 shades");
        check((t.color(0, 0, 0) & 0xFFFFFF) == 0 && (t.color(65535, 3, 3) & 0xFF) == 255, "black and white ends");
        // the average of the dither cell follows the level within half a step of the 8-bit colour
        int worst = 0;
        for (int lv = 0; lv <= 65535; lv += 257) {
            int sum = 0;
            for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) sum += (int)(t.color((uint16_t)lv, x, y) & 0xFF);
            const double want = (lv >> 4) * 255.0 / 4095.0;
            worst = std::max(worst, (int)std::lround(std::abs(sum / 16.0 - want) * 100));
        }
        check(worst <= 50, "the dithered average stays within half a colour step");
    }
    // pixel columns: zoomed in, interpolated between column centres; zoomed out, the peak per pixel
    {
        const uint16_t row[4] = {0, 40000, 0, 0};
        std::vector<uint16_t> out(16);
        // columns 0..4 MHz, view 0..4 on 16 pixels: 4 pixels per column
        wfine::pixelLevels16(row, 4, 0, 4, 0, 4, 16, out.data(), 0);
        check(out[5] == out[6] && out[5] > out[4] && out[5] >= 30000 && out[9] < out[5], "a rising and falling ramp around the hot column");
        check(out[5] > 0 && out[5] < 40000, "an in-between level between columns (no stair step)");
        std::vector<uint16_t> big(1000, 100); big[501] = 60000;
        std::vector<uint16_t> o2(10);
        wfine::pixelLevels16(big.data(), 1000, 0, 1000, 0, 1000, 10, o2.data(), 0);
        check(o2[5] == 60000 && o2[4] == 100, "a one-column carrier is kept when zoomed out");
    }
    // the row budget: 64 MiB of 16-bit levels
    {
        const size_t B = (size_t)64 << 20;
        check(wfine::rowsFor(8192, B, 512, 2048) == 2048, "8192 columns: 2048 rows");
        check(wfine::rowsFor(65536, B, 512, 2048) == 512, "65536 columns: 512 rows (64 MiB)");
        check(wfine::rowsFor(32768, B, 512, 2048) == 1024, "32768 columns: 1024 rows");
    }
    // the fine history's rows: a row per framebuffer pixel, at least 512, within 32 MiB (64 MiB at the widest history, at 512 rows)
    {
        check(wfine::historyRows(8192, 1400, 512) == 1400, "8192 columns, 1400 pixels: 1400 rows");
        check(wfine::historyRows(8192, 3000, 512) == 2048, "8192 columns, 3000 pixels: capped at 2048 rows (32 MiB)");
        check(wfine::historyRows(8192, 300, 512) == 512, "a short plot still keeps 512 rows");
        check(wfine::historyRows(65536, 1400, 512) == 512, "65536 columns: 512 rows");
        check(wfine::historyRows(16384, 1400, 512) == 1024, "16384 columns: 1024 rows (32 MiB)");
    }
    // a retune moves the 16-bit rows along
    {
        uint16_t r[6] = {1, 2, 3, 4, 5, 6};
        wfine::shiftRow16(r, 6, 2, 0);
        check(r[0] == 0 && r[1] == 0 && r[2] == 1 && r[5] == 4, "shift right by 2");
        wfine::shiftRow16(r, 6, -3, 9);
        check(r[0] == 2 && r[2] == 4 && r[3] == 9 && r[5] == 9, "shift left by 3, filled in");
    }
    // a new row count keeps the newest rows, newest first
    {
        // a ring of 4 rows of 2 columns: the newest at row 2 (level 30), then row 3 (20), row 0 (10); 3 rows there
        const uint16_t src[8] = {10, 11, 99, 99, 30, 31, 20, 21};
        uint16_t dst[10];
        check(wfine::keepNewest(src, 2, 4, 2, 3, dst, 5) == 3, "three rows kept");
        check(dst[0] == 30 && dst[2] == 20 && dst[4] == 10 && dst[5] == 11 && dst[6] == 0 && dst[9] == 0, "newest first, the rest cleared");
        uint16_t small[4];
        check(wfine::keepNewest(src, 2, 4, 2, 3, small, 2) == 2 && small[0] == 30 && small[3] == 21, "fewer rows: the newest two");
    }
    // the 16-bit low-pass: [1 2 1] down and across
    {
        const uint16_t n[3] = {0, 0, 0}, c[3] = {0, 65535, 0}, o[3] = {0, 0, 0};
        uint16_t out[3];
        wfine::lowpassRow16(n, c, o, 3, out);
        check(out[1] == (2 * 2 * 65535 + 8) / 16 && out[0] == (2 * 65535 + 8) / 16 && out[2] == out[0], "a lone hot level spread");
        const uint16_t f[3] = {40000, 40000, 40000};
        wfine::lowpassRow16(nullptr, f, nullptr, 3, out);
        check(out[0] == 40000 && out[1] == 40000, "a flat row stays flat");
    }
    // the 16-bit view: rows a pixel each, the newest at the top of the ring, dithered colours, zoom rows widened from 8 bits
    {
        uint32_t lut8[256];
        for (int i = 0; i < 256; i++) lut8[i] = 0xFF000000u | (uint32_t)i | ((uint32_t)i << 8) | ((uint32_t)i << 16);
        wfine::Lut16 t; t.build(lut8);
        // 4 rows of 4 columns over 0..4 MHz; row number r has level r * 20000 in every column (rows 0..3, the newest 3 at ring row 0)
        std::vector<uint16_t> lv(16);
        for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) lv[(size_t)((0 + (3 - r)) % 4) * 4 + c] = (uint16_t)(r * 20000);
        plt::WfSrc16 m; m.lv = lv.data(); m.W = 4; m.H = 4; m.wr = 0; m.have = 4; m.lo = 0; m.hi = 4;
        plt::WfView16 v; bool full = false; std::vector<int> dirty;
        check(v.update(m, plt::WfDet{}, 3, t, 1, 0, 4, 4, 1, full, dirty) && full, "the first update makes the whole view");
        check(v.ring == 4 && v.stride == 5 && v.rowsAlloc == 5 && v.px.size() == 25, "ring of 4 rows, a spare column and row");
        const uint32_t* newest = v.px.data() + (size_t)v.rowOf(3) * v.stride;
        const uint32_t* oldest = v.px.data() + (size_t)v.rowOf(0) * v.stride;
        check((oldest[0] & 0xFF) == 0 && (newest[2] & 0xFF) >= 233 && (newest[2] & 0xFF) <= 235, "the oldest row black, the newest bright (60000 of 65535)");
        check(newest[4] == newest[3] && v.rowOf(3) == 0 && v.px[(size_t)4 * 5 + 1] == v.px[1], "the spare column and row copy their neighbours");
        check(!v.update(m, plt::WfDet{}, 3, t, 1, 0, 4, 4, 1, full, dirty), "nothing new: nothing changes");
        check(v.update(m, plt::WfDet{}, 3, t, 2, 0, 4, 4, 1, full, dirty) && full, "a new colour table: made again");
        // a zoom row (8-bit 255 for the newest row) is widened to 65535 and taken in place of the main row
        const uint8_t dl[2 * 4] = {255, 255, 255, 255, 0, 0, 0, 0};
        const uint8_t ok[2] = {1, 0};
        plt::WfSrc ds; ds.lv = dl; ds.W = 4; ds.lo = 0; ds.hi = 4; ds.ok = ok; ds.useLo = 0; ds.useHi = 4; ds.gen = 1;
        plt::WfDet det; det.src = &ds; det.H = 2; det.wr = 0; det.have = 2;
        std::vector<uint16_t> pr;
        check(v.pixRow(m, &det, 3, 3, pr) && pr[0] == 65535 && pr[3] == 65535, "the newest row from the zoom history, widened");
        check(v.pixRow(m, &det, 3, 2, pr) && pr[0] == 40000, "a row the zoom history lacks comes from the main history");
        check(!v.pixRow(m, &det, 3, 4, pr) && !v.pixRow(m, &det, 3, -1, pr), "rows outside the history are not there");
    }
    if (fails) { printf("%d failed\n", fails); return 1; }
    printf("wf_fine: all passed\n");
    return 0;
}
