// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The action row every mode shows above its Simple view or its tabs: the "what do I do next" line, [Auto setup] and [Reset this mode].
// Auto setup: Auto gain, the mode's own bandwidth and sample rate, and the fine frequency (a narrow capture only: the strongest peak near the tuned
// frequency). Reset this mode: frequency, bandwidth and sample rate back to the mode's defaults, custom width and rate cleared. Both say what they did
// and keep an Undo for 12 seconds.
#include "app.h"
#include "mode_panel.h"
#include "state/presets_app.h"
#include <cstdio>
#include <string>

namespace {

struct Undo {
    bool have = false;
    double until = 0;
    std::string what, family;         // the note ("Auto setup: ...") and the mode it belongs to
    dect2::presets::Preset preset;    // frequency, rate, bandwidth, gain
    RxWidthSnap width;
    bool agcOn = false;
};
Undo gUndo;

bool hasRadioRunning(const App& a) { return a.devIdx >= 0 && a.devIdx < (int)a.devices.size(); }

void snapshot(App& a, const char* what) {
    gUndo = Undo{};
    gUndo.have = true;
    gUndo.until = ImGui::GetTime() + 12;
    gUndo.what = what;
    gUndo.family = presetsapp::modeKey(a);
    gUndo.preset = presetsapp::capture(a, "undo");
    gUndo.width = rxWidthSnapshot(a);
    gUndo.agcOn = a.agcOn;
}

void doUndo(App& a) {
    if (!gUndo.have || gUndo.family != presetsapp::modeKey(a)) { gUndo.have = false; return; }
    a.agcOn = gUndo.agcOn;
    rxWidthRestore(a, gUndo.width);
    presetsapp::apply(a, gUndo.preset);
    gUndo.have = false;
}

void resetThisMode(App& a) {
    snapshot(a, tr("Mode reset to its defaults"));
    if (rxWidthIsCustom(a)) rxWidthReset(a);
    presetsapp::resetModeToDefaults(a);
}

}  // namespace

// One row above the tabs of every mode, right-aligned: the Undo note, "Reset this mode", Simple / Advanced.
void modeActionBar(App& a) {
    navaidFetchTick(a);
    const bool radio = hasRadioRunning(a);
    const bool level = modepanel::available(a);
    if (gUndo.have && ImGui::GetTime() >= gUndo.until) gUndo.have = false;
    const bool undo = gUndo.have && gUndo.family == presetsapp::modeKey(a);
    if (undo || radio || level) {
        ImGui::PushID("##modeactions");
        const ImGuiStyle& st = ImGui::GetStyle();
        const float sp = st.ItemSpacing.x, gap = 14 * gUi;
        const auto bw = [&](const char* t) { return ImGui::CalcTextSize(t).x + 2 * st.FramePadding.x; };
        const std::string note = undo ? ellipsize(gUndo.what, 260 * gUi) : std::string();
        float w = 0;
        if (undo) w += ImGui::CalcTextSize(note.c_str()).x + sp + bw(tr("Undo"));
        if (radio) w += (w > 0 ? sp : 0.f) + bw(tr("Reset this mode"));
        if (level) w += (w > 0 ? gap : 0.f) + modepanel::levelBarWidth();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, ImGui::GetContentRegionAvail().x - w));
        if (undo) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", note.c_str());
            if (note != gUndo.what && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", gUndo.what.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("Undo"))) doUndo(a);
        }
        if (radio) {
            if (undo) ImGui::SameLine();
            if (ImGui::SmallButton(tr("Reset this mode"))) resetThisMode(a);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Put this mode's frequency, bandwidth and sample rate back to its defaults. Other modes and your other settings stay as they are."));
        }
        if (level) {
            if (undo || radio) ImGui::SameLine(0, gap);
            modepanel::levelBar(a, false);
        }
        ImGui::PopID();
    }
    firstStartHint(a);   // what the first Start of a mode did, with its undo, while there is something to say
    ImGui::Spacing();
}
