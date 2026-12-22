// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// A bookmark that opens a mode with its settings: the mode's own settings (state/mode_settings.h) go into the bookmark as options "set.<name>", and come
// back when it is recalled. The few modes whose settings live in the App (FM, TETRA, analogue TV) take part through the settings table (state/prefs.cpp).
#include "mode_bookmark.h"
#include "../state/mode_settings.h"

namespace {
const char* appPrefix(int family, bool fm) { return fm ? "fm" : family == 8 ? "atv" : family == 46 ? "tetra" : nullptr; }
bool ours(const std::string& k) { return k.compare(0, std::strlen(modeset::kOption), modeset::kOption) == 0; }

// settings a recall could not place yet: the screen that holds them has not been opened since the start. Tried again for a moment while the mode is up
struct Wait { int family = -1; std::map<std::string, std::string> want; int frames = 0; } gWait;

bool place(App& a, std::map<std::string, std::string>& want) {
    bool changed = false;
    if (const char* p = appPrefix(a.family, a.fmMode)) changed = appSettingsApply(a, p, want);
    return !modeset::apply(a.family, plat::prefs(), want).empty() || changed;
}
}  // namespace

std::map<std::string, std::string> modeSettingsOf(const App& a, int family, bool fm) {
    std::map<std::string, std::string> v = modeset::capture(family, plat::prefs()), o;
    if (const char* p = appPrefix(family, fm)) appSettingsCapture(a, p, v);
    for (const auto& kv : v) o[modeset::kOption + kv.first] = kv.second;
    return o;
}

int modeSettingsCount(const std::map<std::string, std::string>& options) {
    int n = 0;
    for (const auto& kv : options) n += ours(kv.first);
    return n;
}
void modeSettingsDrop(std::map<std::string, std::string>& options) {
    for (auto it = options.begin(); it != options.end();) it = ours(it->first) ? options.erase(it) : std::next(it);
}

bool modeSettingsRecall(App& a, const std::map<std::string, std::string>& options) {
    gWait = Wait();
    std::map<std::string, std::string> want;
    for (const auto& kv : options) if (ours(kv.first)) want[kv.first.substr(std::strlen(modeset::kOption))] = kv.second;
    if (want.empty()) return false;
    // the mode was not open yet since the start: its tick loads its settings, so that they are known before the radio opens
    if (!a.engine.running() && !modeset::registry().known(a.family))
        if (const ModeUi* mu = modeUi(a.family)) if (mu->tick) { modeset::Scope s(a.family); mu->tick(a); }
    const bool changed = place(a, want);
    if (!want.empty()) { gWait.family = a.family; gWait.want = std::move(want); gWait.frames = 30; }
    return changed;
}

void modeSettingsFrame(App& a) {
    if (gWait.frames <= 0) return;
    if (a.family != gWait.family) { gWait = Wait(); return; }
    gWait.frames--;
    const bool changed = place(a, gWait.want);
    if (gWait.want.empty() || gWait.frames <= 0) gWait = Wait();
    if (changed && a.engine.running()) { a.engine.stop(); startReceiver(a); }   // read when the receiver starts
}
