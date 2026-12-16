// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The colours of the interface (app/ui/palette_data.h): every colour that text is drawn in keeps a WCAG contrast ratio of 4.5:1 on every
// surface it is drawn on.
#include "ui/palette_data.h"
#include <cstdio>

int main() {
    const uipal::Palette& p = uipal::palette();
    struct Named { const char* name; uipal::C c; };
    const Named texts[] = {{"text", p.text}, {"dim", p.dim}, {"bright", p.bright}, {"accent", p.accent}, {"ok", p.ok}, {"warn", p.warn}};
    const Named surfaces[] = {{"bg", p.bg}, {"rail", p.rail}, {"head", p.head}, {"frame", p.frame}, {"plotBg", p.plotBg}};
    int failures = 0;
    for (const Named& t : texts) for (const Named& s : surfaces) {
        const float r = uipal::ratio(t.c, s.c);
        if (r < uipal::kTextMinRatio) { failures++; std::printf("FAIL: %s on %s has %.2f:1\n", t.name, s.name, r); }
    }
    for (const Named& t : {Named{"text", p.text}, Named{"bright", p.bright}}) for (const Named& s : {Named{"button", p.button}, Named{"select", p.select}}) {   // labels of controls and selected rows
        const float r = uipal::ratio(t.c, s.c);
        if (r < uipal::kTextMinRatio) { failures++; std::printf("FAIL: %s on %s has %.2f:1\n", t.name, s.name, r); }
    }
    std::printf(failures ? "%d failure(s)\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
