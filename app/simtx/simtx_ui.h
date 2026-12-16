// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// SimTX mode (docs/SIMTX.md): Tools > Advanced > SimTX. SimTX receives from a SimTX game server instead of the
// radio, marks who transmits in the game on the spectrum, and sends Transmit into the SimTX app on this computer. Switching it off puts the radio and
// the transmit destination back as they were.
#pragma once
#include "dect2/net/simtx_stations.h"
#include <vector>

struct App;

bool simtxOn();
void simtxSet(App& a, bool on);                   // on or off (not while transmitting)
void simtxStrip(App& a);                          // every frame: keeps SimTX mode going; while on, draws who is on air at the cursor and moves it right
std::vector<dect2::simtx::TxMark> simtxMarks();   // the game's transmitters (empty when SimTX is off)
void simtxLayer(App& a, bool labels);             // the marks on the spectrum / waterfall plot (inside BeginPlot)
