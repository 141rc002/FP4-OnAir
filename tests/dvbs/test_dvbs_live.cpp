// A live DVB-S carrier wider than 12 MHz must not stutter (#994): a fake radio (realtimeHardware true) delivers a 15 Msym/s DVB-S signal at 30 Msps, paced
// by the clock like a real one. Once the stream is locked and the programme is found, a few seconds later the radio ring has lost no samples, the DVB-S
// decoder queue has dropped no symbols (the engine log would say so) and the transport stream has no continuity errors.
#include "dect2/dvbs/dvbs_gen.h"
#include "dect2/engine/engine.h"
#include "dect2/source/source.h"
#include <atomic>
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
                gen_->generate(blk.data(), blk.size());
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
private:
    std::unique_ptr<ModeSynth> gen_;
    std::atomic<bool> run_{false};
    std::thread th_;
};

size_t keepUpLines(Engine& e) {
    size_t total = 0, n = 0;
    for (const auto& l : e.logSnapshot(total)) if (l.find("cannot keep up") != std::string::npos) n++;
    return n;
}
}

int main() {
    setTestSourceFactory([](const DeviceInfo&) { return std::unique_ptr<IqSource>(new PacedRadio()); });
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
    std::this_thread::sleep_for(std::chrono::seconds(6));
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
