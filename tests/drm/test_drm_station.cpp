// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The broadcast station on a live DRM transmitter (tx/tx_station.h): its text line is the text message and its picture the slide show, through the
// OFDM chain into the receiver; a new song and a new picture (a new station version) replace both, and a change of the station name alone leaves the text alone.
#include "dect2/drm/drm_gen.h"
#include "dect2/drm/drm_rx.h"
#include "dect2/tx/tx_station.h"
#include <cstdio>
#include <string>
#include <vector>
using namespace dect2;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

int main() {
    TxStation st;
    st.setText("Welcome to OnAir");
    std::string err;
    CHECK(st.setPicture("picture", drmGenPng(32, 24, 1), err), "picture 1: %s", err.c_str());

    DrmTxConfig cfg;
    cfg.mode = 1;
    cfg.textMessage = true;
    cfg.station = [&st] { return st.live(); };
    cfg.dataApp = 0x002;
    cfg.dataPackets = 12;
    cfg.dataSource = makeDrmStationSource(cfg.station);
    DrmTransmitter tx(cfg, nullptr);
    CHECK(tx.ok(), "transmitter rejected");
    if (!tx.ok()) return 1;
    DrmReceiver rx;
    rx.setSilent(true);
    rx.configure(tx.sampleRate());

    std::string textNow;
    DrmSlide slideNow;
    int slides = 0;
    uint64_t tseq = 0;
    int phase = 0;
    std::vector<uint8_t> px1, px2;
    drmGenPngPixels(32, 24, 1, px1);
    drmGenPngPixels(32, 24, 2, px2);
    std::vector<cf32> buf;
    double t = 0;
    int toggleOnName = 0;
    for (int sf = 0; sf < 400 && phase < 3; sf++) {
        buf.clear();
        tx.superFrame(buf);
        for (size_t at = 0; at < buf.size(); at += 4096) rx.feed(buf.data() + at, std::min<size_t>(4096, buf.size() - at));
        t += (double)buf.size() / tx.sampleRate();
        DrmTelemetry tel;
        if (rx.telemetry(tel, tseq)) { tseq = tel.seq; textNow = tel.textMessage; }
        int sid = 0; DrmSlide s;
        while (rx.takeSlide(sid, s)) { slideNow = s; slides++; }
        if (phase == 0 && textNow == "Welcome to OnAir" && slideNow.w == 32 && slideNow.rgba == px1) {
            CHECK(slideNow.name == "slide.png", "slide name '%s'", slideNow.name.c_str());
            phase = 1;
            st.setName("Some other name");           // the name alone: the text line stays, no new text message
            st.setNowPlaying("Blue Monday", "New Order", "", 0, 0, {});
            CHECK(st.setPicture("picture", drmGenPng(32, 24, 2), err), "picture 2: %s", err.c_str());
        } else if (phase == 1 && textNow == "New Order - Blue Monday" && slideNow.w == 32 && slideNow.rgba == px2) {
            phase = 2;
            st.setName("Yet another name");          // the line is the same: the text message is not sent again
            toggleOnName = 0;
        } else if (phase == 2) {
            toggleOnName++;
            if (toggleOnName >= 12) phase = 3;
            CHECK(textNow == "New Order - Blue Monday", "text changed to '%s' after the name changed", textNow.c_str());
        }
    }
    CHECK(phase == 3, "stopped in phase %d: text '%s', slides %d, last slide %dx%d after %.1f s", phase, textNow.c_str(), slides, slideNow.w, slideNow.h, t);
    CHECK(slides >= 2, "%d pictures received", slides);
    printf(fails ? "FAILED\n" : "OK\n");
    return fails ? 1 : 0;
}
