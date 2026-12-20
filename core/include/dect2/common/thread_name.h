// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// Names the threads of the app so profilers, debuggers, Activity Monitor, htop and crash reports show what each one does.
//
//   setThreadName("onair-dec")        names the calling thread (call first thing inside a thread function)
//   namedThread("onair-rec", fn, a..) std::thread that runs fn(a...) and is named before it starts working
//
// Linux keeps 15 characters (the kernel limit; longer names would make pthread_setname_np fail, so they are cut), macOS 63, Windows uses
// SetThreadDescription (Windows 10 1607+, looked up at run time so older systems just skip it), Android is Linux. Use short stable names
// "onair-<what>", with the receiver number appended where several run ("onair-rx2"). No behaviour change: naming never fails or throws.
#pragma once
#include <cstddef>
#include <string>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
// (the platform calls are in core/src/common/thread_name.cpp: windows.h and the pthread headers stay out of the ~1,000 files that include this)

namespace dect2 {

// The name as it is kept for a limit of maxLen characters (maxLen 15 = Linux)
inline std::string clipThreadName(const char* name, size_t maxLen = 15) {
    std::string s = name ? name : "";
    if (s.size() > maxLen) s.resize(maxLen);
    return s;
}

// The longest name the platform keeps
constexpr size_t kThreadNameMax =
#if defined(__APPLE__)
    63;
#elif defined(_WIN32)
    256;
#else
    15;
#endif

void setThreadName(const char* name);

// The name the calling thread has now (empty when the platform cannot tell); used by the tests
std::string currentThreadName();

// The class of work a thread does by its name: 2 = background (saving, clean-up, watchdogs: may run late and slowly), 1 = utility (uploads
// and downloads nobody waits on), 0 = everything else (keeps what the system gives it; the sample path sets its own priority).
int threadNameClass(const char* name);

// The calling thread gets the scheduling its name asks for (macOS: a QoS class, so the efficiency cores take it and the timers coalesce;
// Linux: a higher nice value). Best effort; nothing happens for class 0.
void applyThreadNameClass(const char* name);

// Scheduling class by name pattern (perf-power-030, docs/PERFORMANCE-POWER.md), used by dect2::power::setThreadQos() on request only.
// namedThread() below applies threadNameClass() instead (perf-ui-030): DSP threads keep what the system gives them, so the sample
// path is never moved to the efficiency cores by its name.
enum class ThreadQos { Normal, Utility, Background };
ThreadQos threadQosForName(const std::string& n);
void setThreadQos(ThreadQos q);

// std::thread that names itself first (and takes the scheduling class of its name, see threadNameClass). Arguments are copied like std::thread does.
template <class F, class... A>
std::thread namedThread(const char* name, F&& fn, A&&... args) {
    return std::thread([n = std::string(name ? name : ""), f = std::decay_t<F>(std::forward<F>(fn)),
                        tup = std::make_tuple(std::decay_t<A>(std::forward<A>(args))...)]() mutable {
        setThreadName(n.c_str());
        applyThreadNameClass(n.c_str());
        std::apply(std::move(f), std::move(tup));
    });
}

// A thread kept in a namespace-scope (static) variable. A plain std::thread that is still joinable when the program exits ends it
// with std::terminate (#871: "terminate called without an active exception" on close, after a webhook or a watch list had started its
// worker). This one detaches instead when it is destroyed; join() and move-assignment work as on std::thread.
class StaticThread : public std::thread {
public:
    StaticThread() noexcept = default;
    StaticThread(std::thread&& t) noexcept : std::thread(std::move(t)) {}
    StaticThread& operator=(std::thread&& t) noexcept {
        if (joinable()) detach();
        std::thread::operator=(std::move(t));
        return *this;
    }
    ~StaticThread() { if (joinable()) detach(); }
};

}  // namespace dect2
