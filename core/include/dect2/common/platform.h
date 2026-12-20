// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// Small OS abstractions used by the core: thread priority.
#pragma once
#include <initializer_list>

// (the platform calls are in core/src/common/platform.cpp: windows.h and the pthread headers stay out of the files that include this)

namespace dect2 {

enum class ThreadPriority {
    Realtime,    // the sample path: must never wait for decoders or the UI
    High,        // playback threads, the spectrum (the display must stay smooth)
    Decode,      // the shared pool's workers: heavy decoder work that should run on the fast cores
    Background   // heavy decoding that can yield to the above (the efficiency cores)
};

// big.LITTLE (Linux): whether the cores are of two kinds, and how many big ones there are (0 on other systems or uniform machines)
bool heteroCores();
int bigCoreCount();

// Best effort: failures (for example missing privileges for a raised priority) are ignored.
void setThreadPriority(ThreadPriority p);

// How many FEC (LDPC) worker threads a decoder may start on a machine with big.LITTLE cores: the workers are held to the big cores
// (setThreadPriority(Decode)), so more of them than those only queue behind each other while the little cores idle, and phones throttle
// when every core runs flat out for a minute (issue #758). Uniform machines keep what the decoder asked for. 0 stays 0 (decode inline);
// otherwise at least one, and at most three on a heterogeneous machine.
inline int fecWorkerCap(int requested, int bigCores, bool hetero) {
    if (requested < 1 || !hetero) return requested;
    const int cap = bigCores < 1 ? 1 : (bigCores > 3 ? 3 : bigCores);
    return requested < cap ? requested : cap;
}
// With fewer than two big cores (one prime core) pinning would squeeze every worker onto that core, so such machines keep the old
// behaviour: no cap and no pinning.
int fecBigCores();
int fecWorkers(int requested);
// Called at the start of each FEC worker thread.
void fecWorkerPriority();

// Builds made with DECT2_WIN_AVX2=ON are compiled for AVX2 throughout: false on a processor that cannot run them (the default build runs anywhere).
inline bool cpuSupportsBuild() {
#if defined(DECT2_REQUIRES_AVX2) && defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
    return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
#else
    return true;
#endif
}

} // namespace dect2
