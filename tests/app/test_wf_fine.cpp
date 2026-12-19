// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The waterfall's fine levels (app/gfx/wf_fine.h): 16-bit levels, the dithered colour table, interpolated pixel columns, the row budget.
#include "../../app/gfx/wf_fine.h"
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
    if (fails) { printf("%d failed\n", fails); return 1; }
    printf("wf_fine: all passed\n");
    return 0;
}
