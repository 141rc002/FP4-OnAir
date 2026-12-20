// DVB-S/S2 receiver front end: input samples at any rate -> matched filter output at one sample per symbol (timing recovered).
#pragma once
#include "dvbs_dsp.h"
#include <atomic>
#include <memory>
#include <vector>

namespace dect2 {
namespace dvbs {

class DvbsFront {
public:
    DvbsFront();
    ~DvbsFront();
    DvbsFront(const DvbsFront&) = delete;
    DvbsFront& operator=(const DvbsFront&) = delete;
    struct Config {
        double fs = 10e6;
        double symbolRate = 5e6;
        double centerHz = 0;       // the carrier relative to the centre of the input
        double rollOff = 0.35;
    };
    void configure(const Config& c);
    void reset();                                           // keeps the configuration, forgets the signal
    void process(const cf32* x, size_t n, std::vector<cf32>& out);   // appends symbols (pipelined: waits for the worker at the end of the call, so all of them)
    void flush(std::vector<cf32>& out);                     // pipelined: waits for the worker and appends the rest; nothing to do otherwise
    // Live sources: mixer, half-bands and resampler run on the caller, the timing loop on a worker thread behind (the hand-off blocks, nothing is
    // dropped). The symbols are the same ones in the same order, and process() returns all of them. Call from the thread that calls process().
    void setPipelined(bool on);
    bool pipelined() const { return pipelined_.load(std::memory_order_relaxed); }
    const Config& config() const { return c_; }
    // the timing loop: the pipeline is drained first, so the caller may change it (the symbols finished meanwhile come out with the next process() or flush())
    SymbolTimer& timer() { drain(); return timer_; }
    const SymbolTimer& timer() const { drain(); return timer_; }
    int halfbands() const { return (int)hb_.size(); }
    double fs1() const { return fs1_; }
    // the symbol rate the timing loop follows: nominal rate times (1 + offset)
    double symbolRateNow() const { return c_.symbolRate * (1.0 + (pipelined_.load(std::memory_order_relaxed) ? rateOff_.load(std::memory_order_relaxed) : timer_.rateOffset())); }
    // Folds the loop's rate offset into the resampler so that the loop works around zero again (call once in a while)
    void recentre();
    void setCenter(double hz) { mix_.setFrequency(hz); c_.centerHz = hz; }

private:
    struct Pipe;
    void drain() const;                  // waits until the worker has nothing left; its output is kept for the next process()/flush()
    void stopPipe();
    Config c_;
    double fs1_ = 0;
    bool bypass_ = false;
    MixDc mix_;
    std::vector<Halfband> hb_;
    std::vector<SplitBuf> stage_;
    PolyResampler rs_;
    SymbolTimer timer_;
    SplitBuf a_, b_, two_;
    std::atomic<bool> pipelined_{false};
    std::atomic<double> rateOff_{0};     // the loop's rate offset as the worker last left it (read from other threads while pipelined)
    std::unique_ptr<Pipe> pipe_;
};

} // namespace dvbs
} // namespace dect2
