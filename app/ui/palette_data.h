// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The colours of the interface, as plain data. There is one look: neutral greys, 1 px rules, one blue for what is selected. Brightness
// (Dark, Light, High contrast) is a setting; Light turns these over in main.cpp, High contrast has its own in a11y_options.h.
// No ImGui here: tests/app/test_palette.cpp checks the text contrast.
#pragma once
#include <algorithm>
#include <cmath>

namespace uipal {

struct C { float r = 0, g = 0, b = 0; };   // sRGB 0..1
constexpr C c8(int r, int g, int b) { return C{r / 255.f, g / 255.f, b / 255.f}; }

struct Palette {
    C bg = c8(22, 22, 22);          // the window
    C rail = c8(28, 28, 28);        // panels, bars, menus
    C head = c8(40, 40, 40);        // the title bar of a panel
    C edge = c8(51, 51, 51);        // rules and separators
    C ctlEdge = c8(59, 59, 59);     // the outline of a control
    C text = c8(214, 214, 214);
    C dim = c8(160, 160, 160);      // labels, hints, units
    C bright = c8(240, 240, 240);
    C accent = c8(79, 151, 212);    // the selected thing
    C select = c8(35, 73, 107);     // the fill of a selected row, tab or button
    C frame = c8(32, 32, 32);       // inputs
    C button = c8(43, 43, 43);
    C plotBg = c8(16, 16, 16);
    C ok = c8(90, 164, 105), warn = c8(217, 164, 65), error = c8(224, 86, 76);   // status only
};
inline const Palette& palette() { static const Palette p; return p; }

// WCAG 2.x contrast of two sRGB colours
inline float lum(const C& c) {
    auto l = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * l(c.r) + 0.7152f * l(c.g) + 0.0722f * l(c.b);
}
inline float ratio(const C& a, const C& b) { const float x = lum(a), y = lum(b); return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f); }
constexpr float kTextMinRatio = 4.5f;   // WCAG AA for text, on every surface text is drawn on

}   // namespace uipal
