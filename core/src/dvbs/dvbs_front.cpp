// DVB-S/S2 receiver front end, see dvbs_front.h.
#include "dvbs_front.h"
#include "dect2/common/thread_name.h"
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace dect2 {
namespace dvbs {

// The worker of a pipelined front end: jobs (a chunk at two samples per symbol, then the symbols the timing loop made of it) go round
// free -> work -> done -> free. Four jobs: one being filled by the caller, one queued, one in the worker, one waiting to be collected.
struct DvbsFront::Pipe {
    struct Job { SplitBuf two; std::vector<cf32> out; };
    Job jobs[4];
    std::mutex mu;
    std::condition_variable cvWork, cvDone;
    std::deque<Job*> work, done, freeJ;
    std::vector<cf32> ready;             // finished symbols not yet handed to the caller, in order
    bool busy = false, quit = false;
    std::thread th;
    // caller side, mu held: takes the finished jobs' symbols
    void collect() {
        while (!done.empty()) {
            Job* j = done.front(); done.pop_front();
            ready.insert(ready.end(), j->out.begin(), j->out.end());
            j->out.clear();
            freeJ.push_back(j);
        }
    }
};

DvbsFront::DvbsFront() = default;
DvbsFront::~DvbsFront() { stopPipe(); }

void DvbsFront::stopPipe() {
    if (!pipe_) return;
    { std::lock_guard<std::mutex> lk(pipe_->mu); pipe_->quit = true; }
    pipe_->cvWork.notify_all();
    if (pipe_->th.joinable()) pipe_->th.join();
    pipe_.reset();
}

void DvbsFront::drain() const {
    if (!pipe_) return;
    std::unique_lock<std::mutex> lk(pipe_->mu);
    pipe_->cvDone.wait(lk, [&] { return pipe_->work.empty() && !pipe_->busy; });
    pipe_->collect();
}

void DvbsFront::setPipelined(bool on) {
    if (on == pipelined_.load()) return;
    if (!on) { drain(); }               // the symbols still inside come out with the next process() or flush()
    else { rateOff_ = timer_.rateOffset(); }
    pipelined_ = on;
}

void DvbsFront::flush(std::vector<cf32>& out) {
    if (!pipe_) return;
    drain();
    std::lock_guard<std::mutex> lk(pipe_->mu);
    out.insert(out.end(), pipe_->ready.begin(), pipe_->ready.end());
    pipe_->ready.clear();
}

void DvbsFront::configure(const Config& c) {
    c_ = c;
    mix_.configure(c.fs, c.centerHz);
    // decimate by two while at least three samples per symbol remain
    int k = 0;
    while (c.fs / (double)(1 << (k + 1)) >= 3.0 * c.symbolRate && k < 8) k++;
    hb_.assign((size_t)k, Halfband());
    stage_.assign((size_t)k + 1, SplitBuf());
    fs1_ = c.fs / (double)(1 << k);
    rs_.configure(fs1_ / (2.0 * c.symbolRate));
    // exactly two samples per symbol: the resampler would be an identity (its phase-0 taps are a unit impulse), so the samples go to the timing loop as
    // they are and the loop absorbs the small symbol rate offset of the transmitter (about 0.14 CPU-s per s at 10 Msps, 5 Msym/s)
    bypass_ = false;   // was: skip the resampler at exactly 2 samples per symbol: lost VL-SNR (dvbs_vlsnr) lock, the loop alone cannot absorb the offset
    // the matched filter spans 2 * hs symbols: the tails of a root raised cosine pulse fall off more slowly the smaller the roll-off, so a small
    // roll-off needs a longer filter (the truncation stays below -40 dB; each symbol of span costs four multiply-adds per sample of the filter)
    const int hs = c.rollOff >= 0.30 ? 6 : c.rollOff >= 0.20 ? 8 : c.rollOff >= 0.10 ? 10 : 12;
    timer_.configure(c.rollOff, hs);
    reset();
}

void DvbsFront::reset() {
    if (pipe_) { drain(); std::lock_guard<std::mutex> lk(pipe_->mu); pipe_->ready.clear(); }
    mix_.reset();
    for (auto& h : hb_) h.reset();
    rs_.reset();
    timer_.reset();
    rateOff_ = timer_.rateOffset();
    a_.clear(); b_.clear(); two_.clear();
}

void DvbsFront::recentre() {
    if (bypass_) return;
    drain();                              // the loop is idle while its offset is folded into the resampler                  // no resampler: the loop keeps the offset itself
    const double off = timer_.rateOffset();
    // the loop found that the symbols come (1 + off) times faster than nominal: the resampler should produce 2 samples per real symbol
    c_.symbolRate *= (1.0 + off);
    rs_.setRatio(fs1_ / (2.0 * c_.symbolRate));
    timer_.shiftIntegrator(off);
    rateOff_ = timer_.rateOffset();
}

void DvbsFront::process(const cf32* x, size_t n, std::vector<cf32>& out) {
    const bool pipe = pipelined_.load(std::memory_order_relaxed) && !bypass_;
    if (pipe && !pipe_) {
        pipe_.reset(new Pipe());
        for (auto& j : pipe_->jobs) pipe_->freeJ.push_back(&j);
        Pipe* p = pipe_.get();
        p->th = dect2::namedThread("onair-dvbs-tim", [this, p] {
            std::unique_lock<std::mutex> lk(p->mu);
            for (;;) {
                p->cvWork.wait(lk, [&] { return p->quit || !p->work.empty(); });
                if (p->work.empty()) return;          // quit, and nothing queued
                Pipe::Job* j = p->work.front(); p->work.pop_front();
                p->busy = true;
                lk.unlock();
                timer_.process(j->two, j->out);
                rateOff_.store(timer_.rateOffset(), std::memory_order_relaxed);
                lk.lock();
                p->busy = false;
                p->done.push_back(j);
                p->cvDone.notify_all();
            }
        });
    }
    if (pipe_ && !pipe) flush(out);       // switched off: the symbols still inside come before the new ones
    size_t done = 0;
    while (done < n) {
        const size_t m = std::min<size_t>(4096, n - done);
        a_.clear();
        mix_.process(x + done, m, a_);
        done += m;
        SplitBuf* cur = &a_;
        for (size_t k = 0; k < hb_.size(); k++) {
            stage_[k].clear();
            hb_[k].process(*cur, cur->size(), stage_[k]);
            cur = &stage_[k];
        }
        if (bypass_) { timer_.process(*cur, out); continue; }
        if (!pipe) {
            two_.clear();
            rs_.process(*cur, cur->size(), two_);
            timer_.process(two_, out);
            continue;
        }
        Pipe::Job* j;
        {   // a free job: the worker is at most two chunks behind, the caller waits for it here and nowhere else
            std::unique_lock<std::mutex> lk(pipe_->mu);
            pipe_->collect();
            pipe_->cvDone.wait(lk, [&] { pipe_->collect(); return !pipe_->freeJ.empty(); });
            j = pipe_->freeJ.front(); pipe_->freeJ.pop_front();
        }
        j->two.clear();
        rs_.process(*cur, cur->size(), j->two);
        {
            std::lock_guard<std::mutex> lk(pipe_->mu);
            pipe_->work.push_back(j);
        }
        pipe_->cvWork.notify_one();
    }
    if (pipe) {
        // every call returns all the symbols of its input, exactly as the single thread does, so the receiver's counters and the moments it changes the
        // loop stay the same (a wait of at most two chunks; the overlap is between the chunks of one call, 16 of them for a radio's 64k block)
        drain();
        std::lock_guard<std::mutex> lk(pipe_->mu);
        if (!pipe_->ready.empty()) { out.insert(out.end(), pipe_->ready.begin(), pipe_->ready.end()); pipe_->ready.clear(); }
    }
}

} // namespace dvbs
} // namespace dect2
