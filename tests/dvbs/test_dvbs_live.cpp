// A live DVB-S carrier wider than 12 MHz must not stutter (#994): a fake radio (realtimeHardware true) delivers a 15 Msym/s DVB-S signal at 30 Msps, paced
// by the clock like a real one. Once the stream is locked and the programme is found, a few seconds later the radio ring has lost no samples, the DVB-S
// decoder queue has dropped no symbols (the engine log would say so) and the transport stream has no continuity errors.
#include "dect2/dvbs/dvbs_gen.h"
#include "dect2/engine/engine.h"
#include "dect2/source/source.h"
#include <atomic>
#include <map>
#include <string>
#include <ctime>
#if defined(__linux__)
#include <dirent.h>
#include <fstream>
#include <unistd.h>
#endif
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

using namespace dect2;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

namespace {
constexpr double kFs = 30e6, kBaud = 15e6;

class PacedRadio : public IqSource {
public:
    bool start(const TuneSettings& s, IqRing& ring, std::string&) override {
        SynthConfig sc;
        sc.mode = 8; sc.snrDb = 20;
        sc.modeOpt[0] = 1; sc.modeOpt[2] = 3;   // DVB-S, QPSK 3/4
        sc.modeVal[0] = kBaud;
        gen_ = makeDvbsSynth(sc, s.sampleRate);
        if (!gen_) return false;
        run_ = true;
        th_ = std::thread([this, &ring, rate = s.sampleRate] {
            std::vector<cf32> blk(1 << 16);
            const auto t0 = std::chrono::steady_clock::now();
            uint64_t sent = 0;
            while (run_) {
                timespec a{}, b{};
                clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a);
                gen_->generate(blk.data(), blk.size());
                clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b);
                genNs += (uint64_t)((b.tv_sec - a.tv_sec) * 1000000000LL + (b.tv_nsec - a.tv_nsec));
                genSamples += blk.size();
                sent += blk.size();
                std::this_thread::sleep_until(t0 + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>((double)sent / rate)));
                ring.write(blk.data(), blk.size());
            }
        });
        return true;
    }
    void stop() override { run_ = false; if (th_.joinable()) th_.join(); }
    bool retune(const TuneSettings&, std::string&) override { return true; }
    double sampleRate() const override { return kFs; }
    bool realtimeHardware() const override { return true; }
public:
    std::atomic<uint64_t> genNs{0}, genSamples{0};   // the generator's own CPU time and output: does the test, not the receiver, set the pace?
private:
    std::unique_ptr<ModeSynth> gen_;
    std::atomic<bool> run_{false};
    std::thread th_;
};

// CPU seconds of every thread of this process by name (Linux: /proc/self/task), to see which stage is short of a core
std::map<std::string, double> threadCpu() {
    std::map<std::string, double> m;
#if defined(__linux__)
    const double tick = (double)sysconf(_SC_CLK_TCK);
    if (DIR* d = opendir("/proc/self/task")) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            const std::string base = std::string("/proc/self/task/") + e->d_name;
            std::string name, stat;
            std::getline(std::ifstream(base + "/comm"), name);
            std::getline(std::ifstream(base + "/stat"), stat);
            const size_t rp = stat.rfind(')');
            if (rp == std::string::npos) continue;
            // fields after the name: state is 3, utime 14, stime 15
            unsigned long long ut = 0, st = 0;
            if (sscanf(stat.c_str() + rp + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &ut, &st) == 2)
                m[name + "/" + e->d_name] += (double)(ut + st) / tick;
        }
        closedir(d);
    }
#endif
    return m;
}

size_t keepUpLines(Engine& e) {
    size_t total = 0, n = 0;
    for (const auto& l : e.logSnapshot(total)) if (l.find("cannot keep up") != std::string::npos) n++;
    return n;
}
}

PacedRadio* g_radio = nullptr;

int main() {
    setTestSourceFactory([](const DeviceInfo&) { auto* r = new PacedRadio(); g_radio = r; return std::unique_ptr<IqSource>(r); });
    Engine e;
    DeviceInfo dev;
    dev.kind = DeviceInfo::HackRF; dev.board = "HackRF Pro"; dev.name = "fake wide radio"; dev.maxRateHz = 40e6;
    TuneSettings tune;
    tune.sampleRate = kFs; tune.bandwidthMhz = 25; tune.centerHz = 1500e6;
    tune.synth.mode = 8;
    e.setAutoOffset(false);
    e.setStandard(8);
    FileOptions fo;
    CHECK(e.start(dev, tune, fo), "engine started");
    bool locked = false;
    RxTelemetry t;
    uint64_t seq = 0;
    for (int i = 0; i < 120 && !locked; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        if (e.latestRx(t, seq)) { seq = t.seq; locked = t.standard == 7 && t.dvbs.tsLock; }
    }
    CHECK(locked, "transport stream lock at %.0f Msym/s", kBaud / 1e6);
    std::this_thread::sleep_for(std::chrono::seconds(3));   // settle: the search and the first frames are not judged
    const uint64_t ring0 = e.droppedSamples(), cc0 = e.tsSnapshot().ccErrors, packets0 = e.tsSnapshot().totalPackets;
    const size_t keep0 = keepUpLines(e);
    const auto cpu0 = threadCpu();
    const uint64_t gn0 = g_radio ? g_radio->genNs.load() : 0, gs0 = g_radio ? g_radio->genSamples.load() : 0;
    const auto w0 = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(std::chrono::seconds(6));
    {   // the cost of each thread over the judged window, in CPU seconds per second (1.0 = a whole core)
        const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - w0).count();
        const auto cpu1 = threadCpu();
        printf("  %u cores; per thread over %.1f s (CPU-s per s):\n", std::thread::hardware_concurrency(), wall);
        for (const auto& kv : cpu1) {
            const auto it = cpu0.find(kv.first);
            const double d = kv.second - (it == cpu0.end() ? 0.0 : it->second);
            if (d / wall >= 0.01) printf("    %-28s %.2f\n", kv.first.c_str(), d / wall);
        }
        if (g_radio) {
            const double gs = (double)(g_radio->genSamples.load() - gs0), gn = (double)(g_radio->genNs.load() - gn0) * 1e-9;
            printf("  generator: %.1f Msps made, %.2f CPU-s per s of signal\n", gs / wall / 1e6, gs > 0 ? gn / (gs / kFs) : 0.0);
        }
    }
    const uint64_t ring1 = e.droppedSamples(), cc1 = e.tsSnapshot().ccErrors, packets1 = e.tsSnapshot().totalPackets;
    e.latestRx(t, 0);
    printf("  %s\n", dvbsSummary(t.dvbs).c_str());
    CHECK(packets1 - packets0 > 10000, "%llu transport stream packets in the steady state", (unsigned long long)(packets1 - packets0));
    CHECK(ring1 == ring0, "%llu radio samples lost in the ring", (unsigned long long)(ring1 - ring0));
    CHECK(keepUpLines(e) == keep0, "the DVB-S decoder queue dropped symbols");
    CHECK(cc1 == cc0, "%llu continuity errors", (unsigned long long)(cc1 - cc0));
    e.stop();
    printf(fails ? "dvbs live: FAILED\n" : "dvbs live: ok\n");
    return fails ? 1 : 0;
}
