// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// See sonde_extpred_net.h.
#include "dect2/sonde/sonde_extpred_net.h"
#include "../net/tls_stream.h"
#include "dect2/common/thread_name.h"
#include "dect2/common/version.h"
#include "dect2/tv/iptv.h"
#include <algorithm>
#include <chrono>
#include <random>

namespace dect2 {
namespace sondepred {

namespace {
double steadyS() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
double unixNow() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }
iptv::HttpOptions httpOpts() {
    iptv::HttpOptions o;
    o.userAgent = std::string("OnAir-") + ONAIR_VERSION;
    o.connectTimeoutMs = 15000; o.readTimeoutMs = 30000;
    return o;
}
}  // namespace

// ---- Tawhiri ----------------------------------------------------------------------------------------------------------------------
TawhiriClient::~TawhiriClient() { if (th_.joinable()) th_.join(); }

bool TawhiriClient::request(const std::string& serial, const std::string& base, double lat, double lon, double altM, double unixT, double ascentMs,
                            double burstM, double descentMs, double nowS) {
    if (busy_.load()) return false;
    const std::string url = tawhiriUrl(base, lat, lon, altM, unixT, ascentMs, burstM, descentMs);
    if (url.empty()) return false;   // a server that must not be used, or bad numbers
    {
        std::lock_guard<std::mutex> l(mu_);
        auto it = asked_.find(serial);
        if (it != asked_.end() && nowS - it->second < minGapS) return false;
        asked_[serial] = nowS;
        if (asked_.size() > 64) asked_.erase(asked_.begin());
    }
    if (th_.joinable()) th_.join();
    busy_ = true;
    th_ = namedThread("onair-tawhiri", [this, serial, url] {
        std::string body, err, msg;
        iptv::HttpResult hr;
        iptv::HttpOptions o = httpOpts();
        o.keepErrorBody = true;
        std::vector<PathPoint> path;
        bool ok = false;
        if (url.compare(0, 8, "https://") == 0 && !iptv::httpsAvailable()) msg = "your Tawhiri server: this build has no HTTPS support";
        else if (!iptv::httpRequestAll(url, o, body, hr, 4u << 20)) msg = "your Tawhiri server: " + (hr.error.empty() ? std::string("no answer") : hr.error);
        else if (!parseTawhiri(body, path, err)) msg = "your Tawhiri server: " + err;
        else ok = true;
        std::lock_guard<std::mutex> l(mu_);
        if (ok) {
            ForecastWinds w = windsFromPath(path, "your Tawhiri server");
            w.fetchedUnix = unixNow();
            if (!w.empty()) { done_[serial] = w; count_++; msg = "your Tawhiri server: path received"; }
            else msg = "your Tawhiri server: the path has no winds";
        }
        status_ = msg;
        busy_ = false;
    });
    return true;
}

bool TawhiriClient::get(const std::string& serial, ForecastWinds& w, unsigned& stamp) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = done_.find(serial);
    if (it == done_.end()) return false;
    w = it->second; stamp = count_;
    return true;
}
std::string TawhiriClient::status() const { std::lock_guard<std::mutex> l(mu_); return status_; }

// ---- the feed ---------------------------------------------------------------------------------------------------------------------
PredictionFeedRunner::PredictionFeedRunner() { th_ = namedThread("onair-predfeed", [this] { run(); }); }
PredictionFeedRunner::~PredictionFeedRunner() { quit_ = true; if (th_.joinable()) th_.join(); }

void PredictionFeedRunner::enable(bool on) { on_ = on; }
void PredictionFeedRunner::heard(const std::string& serial) {
    std::lock_guard<std::mutex> l(mu_);
    heardAt_[serial] = steadyS();
    if (heardAt_.size() > 64) heardAt_.erase(heardAt_.begin());
}
std::vector<PredictionFeed::Prediction> PredictionFeedRunner::snapshot() const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<PredictionFeed::Prediction> v;
    for (const auto& kv : latest_) v.push_back(kv.second);
    return v;
}
std::string PredictionFeedRunner::status() const { std::lock_guard<std::mutex> l(mu_); return status_; }

void PredictionFeedRunner::run() {
    std::random_device rd;
    PredictionFeed feed((uint64_t(rd()) << 32) ^ rd());
    std::unique_ptr<TlsStream> st;
    double connectedS = 0, lastReadS = 0;
    auto setStatus = [this](const std::string& s) { std::lock_guard<std::mutex> l(mu_); status_ = s; };
    auto drop = [&](const std::string& why) {
        if (st) st->shutdown();
        st.reset();
        feed.lost(steadyS());
        setStatus("network prediction feed: " + why);
    };
    while (!quit_.load()) {
        const double now = steadyS();
        if (!on_.load()) {
            if (st) { st->shutdown(); st.reset(); feed.lost(now); }
            { std::lock_guard<std::mutex> l(mu_); latest_.clear(); status_.clear(); }
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            continue;
        }
        if (!st) {
            if (!feed.mayConnect(now)) { std::this_thread::sleep_for(std::chrono::milliseconds(300)); continue; }
            // the WSS address from the discovery endpoint, then TLS to it
            std::string body, err;
            iptv::HttpResult hr;
            WssTarget t;
            if (!tlsStreamAvailable()) { feed.lost(now); setStatus("network prediction feed: this build has no TLS"); continue; }
            if (!iptv::httpRequestAll("https://api.v2.sondehub.org/sondes/websocket", httpOpts(), body, hr, 64u << 10) || hr.status != 200 || !parseWssUrl(body, t)) {
                feed.lost(now); setStatus("network prediction feed: no address from the discovery service"); continue;
            }
            st = tlsStreamOpen(t.host, t.port, 8000, false, err);
            if (!st) { feed.lost(now); setStatus("network prediction feed: " + err); continue; }
            st->setReceiveTimeout(1000);
            const std::string up = feed.upgradeRequest(t, now);
            if (up.empty() || !st->writeAll(up.data(), up.size())) { drop("could not connect"); continue; }
            connectedS = lastReadS = now;
            setStatus("network prediction feed: connecting");
            continue;
        }
        // sondes being received now go to the feed, then what it wants written
        std::vector<std::string> hs;
        {
            std::lock_guard<std::mutex> l(mu_);
            for (const auto& kv : heardAt_) if (now - kv.second < 15) hs.push_back(kv.first);
        }
        for (const auto& s : hs) feed.heard(s, now);
        const std::string tk = feed.tick(now);
        if (!tk.empty() && !st->writeAll(tk.data(), tk.size())) { drop("connection lost"); continue; }
        char buf[4096];
        const double t0 = steadyS();
        const long n = st->read(buf, sizeof buf);
        const double t1 = steadyS();
        if (n > 0) {
            lastReadS = t1;
            std::string out, err;
            if (!feed.receive(std::string(buf, (size_t)n), t1, out, err)) { drop(err.empty() ? "connection lost" : err); continue; }
            if (!out.empty() && !st->writeAll(out.data(), out.size())) { drop("connection lost"); continue; }
            if (feed.state() == PredictionFeed::State::Ready) setStatus("network prediction feed: connected");
            auto got = feed.take();
            if (!got.empty()) {
                std::lock_guard<std::mutex> l(mu_);
                for (auto& p : got) latest_[p.serial] = std::move(p);
            }
        } else {
            // <= 0 is a timeout or a close; an answer that came back long before the 1 s timeout is a close or an error
            if (t1 - t0 < 0.5) { drop("connection closed"); continue; }
            if (t1 - lastReadS >= kSilenceS) { drop("nothing received for 90 s"); continue; }
        }
        if (feed.state() != PredictionFeed::State::Ready && t1 - connectedS > kHandshakeS) drop("no answer from the server");
    }
    if (st) st->shutdown();
}

}  // namespace sondepred
}  // namespace dect2
