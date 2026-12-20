// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The platform side of dect2/common/thread_name.h (thread names and scheduling classes), kept out of the header so windows.h and the
// pthread headers are read here once instead of in every file that names a thread.
#include "dect2/common/thread_name.h"
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif
#if defined(__APPLE__)
#include <pthread/qos.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten/threading.h>   // emscripten_set_thread_name
#elif defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace dect2 {

void setThreadName(const char* name) {
    if (!name || !*name) return;
#if defined(_WIN32)
    using Fn = HRESULT(WINAPI*)(HANDLE, PCWSTR);
    static const Fn fn = [] {
        HMODULE k = GetModuleHandleW(L"kernel32.dll");
        return k ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(k, "SetThreadDescription"))) : nullptr;
    }();
    if (!fn) return;
    wchar_t w[kThreadNameMax + 1];
    size_t n = 0;
    for (; name[n] && n < kThreadNameMax; n++) w[n] = (unsigned char)name[n];
    w[n] = 0;
    fn(GetCurrentThread(), w);
#elif defined(__APPLE__)
    pthread_setname_np(clipThreadName(name, kThreadNameMax).c_str());
#elif defined(__EMSCRIPTEN__)
    emscripten_set_thread_name(pthread_self(), clipThreadName(name, kThreadNameMax).c_str());   // the browser has no pthread_setname_np
#else
    pthread_setname_np(pthread_self(), clipThreadName(name, kThreadNameMax).c_str());
#endif
}

std::string currentThreadName() {
#if defined(_WIN32)
    return {};
#else
    char b[80] = {0};
    if (pthread_getname_np(pthread_self(), b, sizeof b) != 0) return {};
    return b;
#endif
}

int threadNameClass(const char* name) {
    static const char* const kBackground[] = {"onair-results", "onair-tmsave", "onair-reap", "onair-plg-dog", "onair-scandb", "onair-msgdb",
                                              "onair-upd", "onair-ntp", "onair-discord", "onair-health"};
    static const char* const kUtility[] = {"onair-mapsend", "onair-mapsend2", "onair-feeds", "onair-feedtargets", "onair-psk", "onair-packs",
                                           "onair-updl", "onair-airport"};
    if (!name) return 0;
    for (const char* n : kBackground) if (std::string(n) == name) return 2;
    for (const char* n : kUtility) if (std::string(n) == name) return 1;
    return 0;
}

void applyThreadNameClass(const char* name) {
    const int c = threadNameClass(name);
    if (!c) return;
#if defined(__APPLE__)
    pthread_set_qos_class_self_np(c == 2 ? QOS_CLASS_BACKGROUND : QOS_CLASS_UTILITY, 0);
#elif defined(__linux__)
    (void)setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), c == 2 ? 10 : 5);
#endif
}

ThreadQos threadQosForName(const std::string& n) {
    auto has = [&](const char* k) { return n.find(k) != std::string::npos; };
    if (has("log") || has("scan") || has("msgdb") || has("hist") || has("update") || has("feed") || has("wspr") || has("psk") || has("discord") ||
        has("upload") || has("tile") || has("sweep") || has("survey"))
        return ThreadQos::Background;
    if (has("-rx") || has("-dec") || has("-dsp") || has("demod") || has("-fft") || has("-spec") || has("-pool") || has("-work")) return ThreadQos::Utility;
    return ThreadQos::Normal;
}

void setThreadQos(ThreadQos q) {
#if defined(__APPLE__)
    if (q == ThreadQos::Utility) pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
    else if (q == ThreadQos::Background) pthread_set_qos_class_self_np(QOS_CLASS_BACKGROUND, 0);
#elif defined(_WIN32)
    if (q == ThreadQos::Background) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#else
    (void)q;
#endif
}

}  // namespace dect2
