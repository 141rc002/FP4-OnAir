// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// Offline DVB-T2-like signal generator used for testing and the built-in synthetic source.
// Produces genuine P1 symbols (S1/S2 signalling) followed by P2/data symbols whose cells are random QPSK.
// Never transmits anything - it only writes samples to memory/files.
#pragma once
#include "dect2/common/ring.h"
#include "t2.h"
#include "t2pilots.h"
#include "t2l1.h"
#include "t2txparams.h"
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include <cstdint>

namespace dect2 {

class T2Generator {
public:
    explicit T2Generator(const TxParams& p);
    ~T2Generator();
    const TxParams& params() const { return p_; }
    int fftN() const { return n_; }
    int guard() const { return g_; }
    int carriers() const { return k_; }
    const PilotMap& pilots() const { return *pm_; }
    int dataSymbols() const { return symbols_ - nP2_; }
    const L1Pre& l1pre() const { return pre_; }
    const L1Post& l1post() const { return post_; }
    int symbolsPerFrame() const { return symbols_; }
    size_t frameLength() const { return (size_t)kP1Len + (size_t)symbols_ * (n_ + g_); }
    void nextFrame(std::vector<cf32>& out); // one full frame: P1 + symbols
    // MISO (s1 = 1 or 4): the frame of MISO group 2 (Alamouti cells, modified pilots), made by the last nextFrame()
    const std::vector<cf32>& lastTx2() const { return tx2_; }
    // With payload: the baseband frames (BBHEADER + data field + padding, before scrambling) sent in the last frame, one per FEC block.
    const std::vector<std::vector<uint8_t>>& lastBbFrames() const { return lastBb_; }
    const std::vector<std::vector<uint8_t>>& lastBbFrames(int plpId) const { return lastBbPlp_.at(plpId); }
    int plpBlocks() const { return plpBlocks_; }
    double tsBitrate(double nativeRate) const;   // with payload: the transport stream rate the PLP really carries at this sample rate (bit/s)

    struct Impl;

private:
    Impl* i_;
    TxParams p_;
    std::unique_ptr<PilotMap> pm_;
    L1Pre pre_;
    L1Post post_;
    int frameNo_ = 0;
    int plpBlocks_ = 0;
    std::vector<std::vector<uint8_t>> lastBb_;
    std::vector<cf32> tx2_;
    std::map<int, std::vector<std::vector<uint8_t>>> lastBbPlp_;
    std::vector<int> plpStart_;                  // multi-PLP: PLP_START of each PLP in the frames it is in
    std::map<int, std::vector<cf32>> tiCache_;   // per PLP id: the interleaved cells of the inter-frame interleaving frame being sent
    long addrCap_ = 0;        // cell addresses after L1 in a frame
    int n_, g_, k_, symbols_, nP2_;
    int s2sig_ = 0;   // the S2 field 1 that P1 and L1-pre signal (6 or 7 for 8K or 32K with GI 1/128, 19/256, 19/128)
};

// How a single-PLP transmitter (tx.cpp) builds its signal in a channel of bwMhz from the panel's parameters p (payload on):
//  - the automatic frame length (about 60 ms at 8 MHz timing) is shortened where it would pass the 250 ms of cl. 8.3.1 (the 1.7 MHz channel);
//  - T2-Lite (s1 3 or 4): the FEC blocks a frame are capped to the 4 Mbit/s of annex I.10 and the 2^18 time-interleaver cells of I.8
//    (t2LiteMaxBlocks); the rest of the frame is dummy cells;
//  - T2-Base (s1 0 or 1) that keeps to every rule of annex I signals T2_BASE_LITE.
struct T2TxPlan {
    TxParams params;       // p with the frame length and the block cap applied
    double frameSec = 0;   // T2-frame duration
    int blocksFit = 0;     // FEC blocks a frame that fit
    int blocks = 0;        // FEC blocks a frame sent
    double fitBps = 0;     // the PLP rate (Kbch - 80 bits a block) if every block that fits were sent
    double plpBps = 0;     // the PLP rate sent, as I.10 counts it
    double tsBps = 0;      // the transport stream rate it carries (T2Generator::tsBitrate)
    bool capped = false;   // T2-Lite: fewer blocks than fit
    bool baseLite = false; // T2-Base within every T2-Lite rule: T2_BASE_LITE is set (params.baseLite)
    bool shortened = false;   // the frame was shortened to stay within 250 ms
};
T2TxPlan t2TxPlan(const TxParams& p, double bwMhz);

} // namespace dect2
