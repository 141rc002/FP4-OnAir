// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The broadcast station on a live HD Radio transmitter (tx/tx_station.h): its name is the SIS station name and HD1's programme name, its song the PSD
// title and artist, its logo the album art (a LOT file), through the FM hybrid signal into the receiver; a new station version (name, song, logo)
// replaces all of them.
#include "dect2/drm/drm_gen.h"
#include "dect2/hdr/hdr_gen.h"
#include "dect2/hdr/hdr_rx.h"
#include "dect2/tx/tx_station.h"
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
using namespace dect2;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static const double kRate = 1e6;

// true when a complete LOT file named "logo.png" with exactly these bytes has arrived
static bool logoArrived(const HdrReceiver& rx, const HdrTelemetry& t, const std::vector<uint8_t>& want) {
    for (const auto& l : t.lots) {
        std::vector<uint8_t> b;
        if (l.complete && l.name == "logo.png" && rx.lotBytes(l.port, l.lot, b) && b == want) return true;
    }
    return false;
}

int main() {
    TxStation st;
    std::string err;
    const std::vector<uint8_t> logo1 = drmGenPng(48, 48, 3), logo2 = drmGenPng(48, 48, 4);
    st.setName("Station One");
    st.setNowPlaying("Song A", "Artist A", "", 0, 0, {});
    CHECK(st.setPicture("logo", logo1, err), "logo 1: %s", err.c_str());
    CHECK(logo1 != logo2, "the two test logos are the same");

    HdrTestContent c = hdrTestContent();
    c.station = [&st] { return st.live(); };
    SynthConfig sc;
    sc.mode = 23; sc.modeOpt[0] = 0; sc.snrDb = 30;
    auto syn = makeHdrSynth(sc, kRate, c);
    HdrReceiver rx;
    rx.configure(kRate);

    std::vector<cf32> x((size_t)(0.5 * kRate));
    int phase = 0;
    uint64_t seq = 0;
    HdrTelemetry t;
    double secs = 0;
    for (int step = 0; step < 160 && phase < 2; step++) {
        syn->generate(x.data(), x.size());
        for (size_t i = 0; i < x.size(); i += 20000) rx.feed(x.data() + i, std::min<size_t>(20000, x.size() - i));
        secs += 0.5;
        rx.telemetry(t, seq); seq = t.seq;
        const HdrProgram* hd1 = t.programs.empty() ? nullptr : &t.programs[0];
        if (phase == 0 && t.stationName == "Station One" && hd1 && hd1->title == "Song A" && hd1->artist == "Artist A" && logoArrived(rx, t, logo1)) {
            CHECK(hd1->name == "Station One", "HD1 programme name '%s'", hd1->name.c_str());
            phase = 1;
            st.setName("Station Two");
            st.setNowPlaying("Song B", "Artist B", "", 0, 0, {});
            CHECK(st.setPicture("logo", logo2, err), "logo 2: %s", err.c_str());
        } else if (phase == 1 && t.stationName == "Station Two" && hd1 && hd1->title == "Song B" && hd1->artist == "Artist B" && logoArrived(rx, t, logo2)) {
            CHECK(hd1->name == "Station Two", "HD1 programme name '%s'", hd1->name.c_str());
            phase = 2;
        }
    }
    const HdrProgram* hd1 = t.programs.empty() ? nullptr : &t.programs[0];
    CHECK(phase == 2, "stopped in phase %d after %.1f s: station '%s', HD1 '%s' / '%s' - '%s', %zu LOT files, state %d", phase, secs, t.stationName.c_str(),
          hd1 ? hd1->name.c_str() : "", hd1 ? hd1->title.c_str() : "", hd1 ? hd1->artist.c_str() : "", t.lots.size(), t.state);
    printf(fails ? "FAILED\n" : "OK\n");
    return fails ? 1 : 0;
}
