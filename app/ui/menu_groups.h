// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The drop-down menus' data, in one place and without ImGui: which tool sits in which of the Receive, Decode, Analyse, Server and Advanced
// menus, and the Mode menu's split of a big category into second-level chunks. app/ui/ui2_shell.cpp draws the menus from it;
// tests/app/test_menu_groups.cpp checks that every tool appears exactly once. Docs: docs/MENUS-5.3.md.
#pragma once
#include <cctype>
#include <cstring>
#include <string>

#ifndef N_
#define N_(s) s
#endif

namespace menugroups {

// ---- the Receive, Decode, Analyse, Server and Advanced menus (5.3: one entry per window, no submenus; windows that belong together are the
// tabs of one window, see ui/window_groups.h) ----
enum class Tool {
    Frequencies, Memory, SharedChannels, Passes, Trunking,
    Map, Messages, Transcripts, InView, VoiceKeys, Recordings, Alerts, Data,
    SignalLab, ModeBuilder, Df, PassiveRadar, Rfi, Propagation, AntDesigner, Rotator, Calibrate,
    Feeds, EchoLink, Swarm,
    Transmit, Generators, Esp32, Plugins,
    Count
};
enum class Menu { Receive, Decode, Analyse, Server, Advanced };
constexpr int kNumMenus = 5;
constexpr int kMaxMenuEntries = 10;   // no menu lists more than this many entries (the test checks it)
inline const char* menuTitle(Menu m) {
    switch (m) {
        case Menu::Receive: return N_("Receive");   case Menu::Decode: return N_("Decode");   case Menu::Analyse: return N_("Analyse");
        case Menu::Server: return N_("Server");     case Menu::Advanced: return N_("Advanced");
    }
    return "";
}
struct ToolItem { Tool id; const char* label; Menu menu; };
// the label is English (tr() runs when it is drawn); within a menu, the order shown
inline const ToolItem* toolItems(int& n) {
    using M = Menu;
    static const ToolItem items[] = {
        {Tool::Frequencies, N_("Frequencies"), M::Receive}, {Tool::Memory, N_("Memory"), M::Receive},
        {Tool::SharedChannels, N_("Shared channel list"), M::Receive}, {Tool::Passes, N_("Passes"), M::Receive},
        {Tool::Trunking, N_("Multi-radio trunking"), M::Receive},
        {Tool::Map, N_("Map"), M::Decode}, {Tool::Messages, N_("Messages"), M::Decode}, {Tool::Transcripts, N_("Transcripts"), M::Decode},
        {Tool::InView, N_("Signals in view"), M::Decode}, {Tool::Recordings, N_("Recordings"), M::Decode}, {Tool::Alerts, N_("Alerts"), M::Decode},
        {Tool::VoiceKeys, N_("Voice keys"), M::Decode}, {Tool::Data, N_("Data and backup"), M::Decode},
        {Tool::SignalLab, N_("Signal Lab"), M::Analyse}, {Tool::ModeBuilder, N_("Mode Builder"), M::Analyse},
        {Tool::Df, N_("Direction finder"), M::Analyse}, {Tool::PassiveRadar, N_("Passive radar"), M::Analyse},
        {Tool::Rfi, N_("Interference hunter"), M::Analyse}, {Tool::Propagation, N_("Propagation"), M::Analyse},
        {Tool::AntDesigner, N_("Antenna designer"), M::Analyse}, {Tool::Rotator, N_("Antenna rotator"), M::Analyse},
        {Tool::Calibrate, N_("Calibrate frequency"), M::Analyse},
        {Tool::Feeds, N_("Data feeds"), M::Server}, {Tool::EchoLink, N_("EchoLink"), M::Server}, {Tool::Swarm, N_("LAN swarm"), M::Server},
        {Tool::Transmit, N_("Transmit"), M::Advanced}, {Tool::Generators, N_("Signal generators"), M::Advanced},
        {Tool::Esp32, N_("nRF24 / ESP32 radio"), M::Advanced}, {Tool::Plugins, N_("Plugins"), M::Advanced},
    };
    n = (int)(sizeof items / sizeof items[0]);
    return items;
}
// case-insensitive substring test for the menu's search entry (an empty query matches everything)
inline bool matchesQuery(const char* label, const char* q) {
    if (!q || !*q) return true;
    const std::string a = label, b = q;
    auto low = [](std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; };
    return low(a).find(low(b)) != std::string::npos;
}

// ---- Alt accelerators of the menu bar (#596): Alt+F opens File, so Alt+F then X-style navigation works as on any Windows program ----
// the numbers 5 (Memory) and 6 (Server) are passed to menuAccelOpen() by memory_ui.cpp and map_send.cpp: keep them
enum class TopMenu { None, File, Mode, View, Receive, Memory, Server, Settings, Help, Decode, Analyse, Advanced };
// the menu an Alt+letter opens (the letter in lower or upper case), or None. One letter per top-level menu, the first letter of its English name
// except Mode (O: Alt+M is the audio mute, audio_control_ui.cpp), Memory (E: the Simple layout's own menu; in the normal layout it opens Receive, where Memory
// now sits), Server (R) and Advanced (N: no Alt+N anywhere in input_map.h); Settings is a plain item, so its letter opens the Settings window.
inline TopMenu menuForAccelerator(char c) {
    switch (std::tolower((unsigned char)c)) {
        case 'f': return TopMenu::File;   case 'o': return TopMenu::Mode;   case 'v': return TopMenu::View;
        case 't': return TopMenu::Receive; case 'e': return TopMenu::Memory; case 'r': return TopMenu::Server;
        case 'd': return TopMenu::Decode;  case 'a': return TopMenu::Analyse; case 'n': return TopMenu::Advanced;
        case 's': return TopMenu::Settings; case 'h': return TopMenu::Help;
        default:  return TopMenu::None;
    }
}

// ---- Mode menu: a category with more than kMaxPerSubmenu modes gets a second level of consecutive chunks (table order) ----
constexpr int kMaxPerSubmenu = 25;
inline int chunkCount(int n) { return n <= kMaxPerSubmenu ? 1 : (n + kMaxPerSubmenu - 1) / kMaxPerSubmenu; }
// chunk i of n rows: [begin, end), sizes differ by at most one
inline void chunkRange(int n, int i, int& b, int& e) {
    const int c = chunkCount(n);
    b = (int)((long long)n * i / c); e = (int)((long long)n * (i + 1) / c);
}

}  // namespace menugroups
