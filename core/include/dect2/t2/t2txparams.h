// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The settings of the DVB-T2 test signal (TxPlp, TxParams), on their own so the radio source settings (source.h) can hold them
// without reading the whole generator, L1 and pilot headers.
#pragma once
#include <cstdint>
#include <functional>
#include <vector>
#include "dect2/t2/t2gen.h"

namespace dect2 {

// One PLP of a multi-PLP test signal (TxParams::plps).
struct TxPlp {
    int id = 0, type = 1;        // PLP_TYPE: 0 common, 1 data type 1, 2 data type 2 (sub-sliced)
    int group = 1;
    int mod = 1, cod = 2;
    bool shortFrame = false, rot = false;
    int ti = 0, blocks = 1;      // TIME_IL_LENGTH (TI blocks N_TI, or P_I when tiType 1); FEC blocks per interleaving frame (PLP_NUM_BLOCKS)
    int tiType = 0;              // TIME_IL_TYPE: 1 = one TI block spread over P_I = ti T2 frames (cl. 6.5.1)
    int iJump = 1, firstFrame = 0;   // FRAME_INTERVAL and FIRST_FRAME_IDX: the PLP is in the frames where (FRAME_IDX - firstFrame) mod iJump = 0
    std::function<void(uint8_t*)> tsSource;
};

struct TxParams {
    int s1 = 0;          // 0 = T2-Base SISO
    int s2field1 = 1;    // FFT size code, see FftMode
    bool mixed = false;  // S2 field 2
    int giIdx = 4;       // see guardName()
    bool ext = false;    // extended carrier mode
    int pp = 0;          // pilot pattern 0..7 = PP1..PP8
    bool tr = false;     // tone-reservation PAPR (reserved carriers left empty)
    int dataSymbols = 0; // symbols per frame after P1 (incl. P2); 0 = auto (~60 ms)
    int l1Mod = 1;       // L1-post modulation: 0 BPSK 1 QPSK 2 16QAM 3 64QAM
    bool l1Scrambled = true; // L1_POST_SCRAMBLED bit; the L1-post is only scrambled when t2Version >= 2 (EN 302 755 cl. 7.2.2)
    int t2Version = 2;       // T2_VERSION: 0 = V1.1.1, 1 = V1.2.1, 2 = V1.3.1
    // T2_BASE_LITE (cl. 7.2.2): a T2-Base signal (s1 0 / 1) that keeps to every rule of annex I, so T2-Lite receivers can take it too
    // (t2TxPlan works it out). Never sent by a T2-Lite signal (s1 3 / 4): there the bit is reserved, and TS 102 831 says it should be 0.
    bool baseLite = false;
    // Carry a real transport stream in PLP 0 (baseband framing, BCH, LDPC, bit/cell/time interleaving, mapping) instead of random cells.
    bool payload = false;
    bool plpShort = false;   // 16200-bit FEC frames (T2-Lite uses these, with the extra code rates 1/3 and 2/5)
    int plpMod = 2;          // 0 QPSK 1 16QAM 2 64QAM 3 256QAM
    int plpCod = 2;          // 0..7 = 1/2 3/5 2/3 3/4 4/5 5/6 1/3 2/5
    bool plpRot = true;      // rotated constellation
    int plpTi = 3;           // time-interleaver blocks per frame (0 = none)
    int plpBlocksMax = 0;    // single PLP with payload: at most this many FEC blocks a frame (0 = as many as fit); the cells left are dummy cells
    int cellId = 0x1001, networkId = 0x3085, systemId = 0x8001;
    int plpId = 0;           // PLP_ID of the data PLP
    uint32_t seed = 1;
    std::vector<TxPlp> plps;   // several PLPs (with payload): common first, then type 1, then type 2, mapped as in clause 8.3.6.3; empty: the single PLP above
    int subSlices = 1;         // SUB_SLICES_PER_FRAME for the type 2 PLPs
    int fefLength = 0, fefInterval = 0;   // mixed signals: the FEF part length (samples) and how often one comes, as signalled in L1-post
    // With payload: a source of 188-byte transport packets for PLP 0 instead of random bytes (set: the packet's sync byte is replaced by the CRC-8 as usual)
    std::function<void(uint8_t*)> tsSource;
};

} // namespace dect2
