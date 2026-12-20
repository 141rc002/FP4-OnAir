// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// KA Link client: frame codec, manifest discovery, and the Hub/Link against a fake mode-app server thread (token, protocol major,
// welcome modes, a second modes message, an oversized frame, a vanished or silent app, a manifest with a dead pid).
#include "dect2/kalink/kalink.h"
#include "../common/test_util.h"
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
using sock_t = SOCKET;
static void closeSock(sock_t s) { closesocket(s); }
static const sock_t badSock = INVALID_SOCKET;
static int pollSock(pollfd* p, int n, int ms) { return WSAPoll(p, ULONG(n), ms); }
static long myPid() { return long(GetCurrentProcessId()); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using sock_t = int;
static void closeSock(sock_t s) { ::close(s); }
static const sock_t badSock = -1;
static int pollSock(pollfd* p, int n, int ms) { return ::poll(p, nfds_t(n), ms); }
static long myPid() { return long(getpid()); }
#endif

using namespace dect2::kalink;
using dect2::mcp::Json;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

static bool waitFor(const std::function<bool()>& f, int ms) {
    auto t0 = Clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count() < ms) {
        if (f()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return f();
}

// a one-client-at-a-time fake mode app
struct FakeApp {
    std::string token = "tok123";
    int welcomeMajor = 1;
    std::atomic<bool> sendModes2{false}, oversize{false}, silent{false}, drop{false}, stop{false};
    std::atomic<int> hellos{0}, pings{0};
    std::string lastHello;
    std::mutex mu;
    int port = 0;
    sock_t ls;
    std::thread th;

    static std::string modeJson(const std::string& id, const std::string& name) {
        return "{\"id\":\"" + id + "\",\"name\":\"" + name + "\",\"family\":\"KAAN\",\"rx\":true,\"tx\":false,\"rate\":768000,\"rates\":[768000,1000000],"
               "\"width\":470000,\"outputs\":[\"audio\",\"video\"],\"tx_inputs\":[\"text\"],"
               "\"settings\":[{\"key\":\"colour\",\"label\":\"Colour\",\"kind\":\"bool\",\"value\":true}],\"help\":\"h\"}";
    }
    static bool sendAll(sock_t c, const std::vector<uint8_t>& v) {
        size_t off = 0;
        while (off < v.size()) {
            auto n = send(c, reinterpret_cast<const char*>(v.data() + off), int(v.size() - off), 0);
            if (n <= 0) return false;
            off += size_t(n);
        }
        return true;
    }
    static bool sendJson(sock_t c, const std::string& s) { return sendAll(c, encodeFrame(KindControl, 0, reinterpret_cast<const uint8_t*>(s.data()), s.size())); }

    void start() {
        ls = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = 0;
        inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        bind(ls, reinterpret_cast<sockaddr*>(&a), sizeof a);
        listen(ls, 4);
        socklen_t sl = sizeof a;
        getsockname(ls, reinterpret_cast<sockaddr*>(&a), &sl);
        port = ntohs(a.sin_port);
        th = std::thread([this] { serve(); });
    }
    void serve() {
        while (!stop) {
            pollfd p{ls, POLLIN, 0};
            if (pollSock(&p, 1, 50) <= 0) continue;
            sock_t c = accept(ls, nullptr, nullptr);
            if (c == badSock) continue;
            client(c);
            closeSock(c);
        }
    }
    void client(sock_t c) {
        FrameParser parser;
        bool welcomed = false;
        uint8_t buf[4096];
        while (!stop) {
            if (drop) { drop = false; return; }
            if (welcomed && sendModes2.exchange(false)) sendJson(c, "{\"type\":\"modes\",\"modes\":[" + modeJson("kaantv", "KAAN-TV") + "," + modeJson("kavl", "KAVL") + "]}");
            if (welcomed && oversize.exchange(false)) {
                std::vector<uint8_t> hdr = {0x01, 0x00, 0x00, 0x01, 5, 0, 0, 0, 0};   // length 16 MiB + 1
                sendAll(c, hdr);
            }
            pollfd p{c, POLLIN, 0};
            if (pollSock(&p, 1, 20) <= 0) continue;
            auto n = recv(c, reinterpret_cast<char*>(buf), int(sizeof buf), 0);
            if (n <= 0) return;
            parser.feed(buf, size_t(n));
            Frame f;
            while (parser.next(f)) {
                if (f.kind != KindControl) continue;
                Json m;
                std::string err;
                if (!dect2::mcp::parseJson(std::string(f.payload.begin(), f.payload.end()), m, err)) continue;
                std::string type = m.strOr("type");
                if (type == "hello") {
                    hellos++;
                    { std::lock_guard<std::mutex> lk(mu); lastHello = m.dump(); }
                    if (m.strOr("token") != token) { sendJson(c, "{\"type\":\"error\",\"code\":\"token\"}"); return; }
                    const Json* pr = m.get("protocol");
                    if (!pr || !pr->isArr() || int(pr->arr[0].num) != 1) { sendJson(c, "{\"type\":\"error\",\"code\":\"protocol\"}"); return; }
                    sendJson(c, "{\"type\":\"welcome\",\"protocol\":[" + std::to_string(welcomeMajor) + ",0],\"app\":\"kaal\",\"name\":\"OnAir KAAL\",\"version\":\"2.7\",\"modes\":[" + modeJson("kaantv", "KAAN-TV") + "]}");
                    welcomed = true;
                } else if (type == "ping") {
                    pings++;
                    if (!silent) sendJson(c, "{\"type\":\"pong\",\"t\":" + std::to_string(int(m.numOr("t", 0))) + "}");
                }
            }
        }
    }
    void writeManifest(const std::string& dir, long pid, const std::string& id = "kaal") {
        fs::create_directories(dir);
        std::ofstream f(fs::path(dir) / (id + ".json"));
        f << "{\"app\":\"kaal\",\"name\":\"OnAir KAAL\",\"version\":\"2.7\",\"protocol\":[1,0],\"port\":" << port << ",\"token\":\"" << token << "\",\"pid\":" << pid << "}";
    }
    void shutdown() {
        stop = true;
        if (th.joinable()) th.join();
        closeSock(ls);
    }
};

static HubOptions fastHub(const std::string& dir) {
    HubOptions o;
    o.dir = dir;
    o.rescanMs = 100;
    o.link.pingMs = 100;
    o.link.silentMs = 600;
    return o;
}

static void testFrames() {
    std::string body = "{\"type\":\"ping\"}";
    auto bytes = encodeFrame(KindControl, 7, reinterpret_cast<const uint8_t*>(body.data()), body.size());
    CHECK(bytes.size() == 9 + body.size(), "frame size %zu", bytes.size());
    CHECK(bytes[0] == uint8_t(5 + body.size()) && bytes[1] == 0 && bytes[4] == 0 && bytes[5] == 7, "header bytes");
    FrameParser p;
    Frame f;
    for (size_t i = 0; i < bytes.size(); i++) {   // one byte at a time: partial reads
        CHECK(!p.next(f), "no frame before the last byte (i=%zu)", i);
        p.feed(&bytes[i], 1);
    }
    CHECK(p.next(f) && f.channel == 7 && f.kind == KindControl && std::string(f.payload.begin(), f.payload.end()) == body, "round trip");
    CHECK(!p.next(f) && !p.failed(), "empty after one frame");
    // two frames in one read
    auto two = bytes;
    two.insert(two.end(), bytes.begin(), bytes.end());
    p.feed(two.data(), two.size());
    CHECK(p.next(f) && p.next(f) && !p.next(f), "two frames");
    // largest allowed, and one more
    std::vector<uint8_t> big(kMaxFrameBytes - 5, 1);
    CHECK(!encodeFrame(KindData, 1, big.data(), big.size()).empty(), "16 MiB frame encodes");
    CHECK(encodeFrame(KindData, 1, big.data(), big.size() + 1).empty(), "over 16 MiB refused");
    FrameParser q;
    uint8_t bad[9] = {0x01, 0x00, 0x00, 0x01, 5, 0, 0, 0, 0};
    q.feed(bad, sizeof bad);
    CHECK(!q.next(f) && q.failed(), "over-long length fails the parser");
    FrameParser r;
    uint8_t shortLen[9] = {2, 0, 0, 0, 5, 0, 0, 0, 0};
    r.feed(shortLen, sizeof shortLen);
    CHECK(!r.next(f) && r.failed(), "a length too short for the header fails");
}

static void testManifest() {
    Manifest m;
    std::string err;
    CHECK(parseManifest("{\"app\":\"kaal\",\"name\":\"N\",\"version\":\"2.7\",\"protocol\":[1,0],\"port\":53917,\"token\":\"ab\",\"pid\":4242}", m, err) && m.port == 53917 && m.pid == 4242 && m.protoMajor == 1, "manifest parses");
    CHECK(!parseManifest("{\"app\":\"kaal\",\"port\":0,\"pid\":1}", m, err), "port 0 refused");
    CHECK(!parseManifest("not json", m, err), "garbage refused");
    CHECK(pidRunning(myPid()), "own pid runs");
    CHECK(!pidRunning(2000000000L), "a huge pid does not run");
    CHECK(!defaultManifestDir().empty(), "default folder known");
}

int main() {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    testFrames();
    testManifest();

    std::string tmp = (fs::temp_directory_path() / ("kalink_test_" + std::to_string(myPid()))).string();
    fs::remove_all(tmp);
    std::string dir = tmp + "/apps";

    // discovery + welcome + modes
    {
        FakeApp app;
        app.start();
        app.writeManifest(dir, myPid());
        Hub hub(fastHub(dir));
        hub.start();
        CHECK(waitFor([&] { return hub.apps().size() == 1; }, 5000), "hub finds the app");
        auto apps = hub.apps();
        if (apps.size() == 1) {
            const AppSnapshot& s = apps[0];
            CHECK(s.appId == "kaal" && s.app == "kaal" && s.name == "OnAir KAAL" && s.version == "2.7", "app identity");
            CHECK(s.modes.size() == 1, "one mode, got %zu", s.modes.size());
            if (s.modes.size() == 1) {
                const ModeInfo& mi = s.modes[0];
                CHECK(mi.id == "kaantv" && mi.name == "KAAN-TV" && mi.family == "KAAN" && mi.group == "KA modes" && mi.rx && !mi.tx, "mode fields");
                CHECK(mi.rate == 768000 && mi.width == 470000 && mi.rates.size() == 2 && mi.rates[1] == 1000000, "mode rates");
                CHECK(mi.outputs.size() == 2 && mi.txInputs.size() == 1 && mi.settings.size() == 1 && mi.help == "h", "mode lists");
            }
        }
        {
            std::lock_guard<std::mutex> lk(app.mu);
            Json h;
            std::string err;
            dect2::mcp::parseJson(app.lastHello, h, err);
            const Json* caps = h.get("caps");
            CHECK(h.strOr("client") == "OnAir" && h.strOr("token") == "tok123" && caps && caps->arr.size() == 16, "hello carries client, token and caps");
        }
        // a second modes message replaces the list
        uint64_t gen = hub.apps()[0].modesGeneration;
        app.sendModes2 = true;
        CHECK(waitFor([&] { auto a = hub.apps(); return a.size() == 1 && a[0].modes.size() == 2 && a[0].modesGeneration > gen; }, 5000), "modes message updates the list");
        // set / show reach the app without blocking; pings flow
        auto l = hub.link("kaal");
        CHECK(l && l->set(0, "colour", Json::boolean(false)) && l->show("kavl"), "set/show queue");
        CHECK(waitFor([&] { return app.pings.load() >= 2; }, 5000), "pings are sent");
        // a dropped connection is noticed and the hub lets go
        app.drop = true;
        CHECK(waitFor([&] { return l->finished(); }, 5000), "disconnect noticed");
        hub.stop();
        app.shutdown();
    }

    // wrong token: refused, and not retried while the manifest stays the same
    {
        FakeApp app;
        app.start();
        app.writeManifest(dir, myPid());
        app.token = "other";   // the manifest keeps what writeManifest saw; server now wants something else
        Hub hub(fastHub(dir));
        hub.start();
        CHECK(waitFor([&] { auto l = hub.link("kaal"); return l && l->finished(); }, 5000), "wrong token ends the link");
        auto l = hub.link("kaal");
        CHECK(l && l->snapshot().state == LinkState::Refused, "state is Refused");
        CHECK(hub.apps().empty(), "no apps listed");
        int h = app.hellos.load();
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        CHECK(app.hellos.load() == h && h == 1, "refused manifest not retried (hellos %d)", app.hellos.load());
        hub.stop();
        app.shutdown();
    }

    // protocol major 2 in the welcome: refused
    {
        FakeApp app;
        app.welcomeMajor = 2;
        app.start();
        app.writeManifest(dir, myPid());
        Hub hub(fastHub(dir));
        hub.start();
        CHECK(waitFor([&] { auto l = hub.link("kaal"); return l && l->finished(); }, 5000), "major 2 ends the link");
        auto l = hub.link("kaal");
        CHECK(l && l->snapshot().state == LinkState::Refused && hub.apps().empty(), "major 2 refused");
        hub.stop();
        app.shutdown();
    }

    // a frame over 16 MiB closes the link
    {
        FakeApp app;
        app.start();
        app.writeManifest(dir, myPid());
        Hub hub(fastHub(dir));
        hub.start();
        CHECK(waitFor([&] { return hub.apps().size() == 1; }, 5000), "connected before the big frame");
        auto l = hub.link("kaal");
        app.oversize = true;
        CHECK(l && waitFor([&] { return l->finished(); }, 5000), "oversized frame closes the link");
        CHECK(l && l->snapshot().state == LinkState::Refused, "oversize is a protocol error");
        hub.stop();
        app.shutdown();
    }

    // an app that stays connected but goes silent: closed within the silent timeout
    {
        FakeApp app;
        app.start();
        app.writeManifest(dir, myPid());
        Hub hub(fastHub(dir));
        hub.start();
        CHECK(waitFor([&] { return hub.apps().size() == 1; }, 5000), "connected before it goes silent");
        auto l = hub.link("kaal");
        app.silent = true;
        auto t0 = Clock::now();
        CHECK(l && waitFor([&] { return l->finished(); }, 5000), "silent app dropped");
        int ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count());
        CHECK(ms < 3000, "dropped within the timeout, took %d ms", ms);
        app.shutdown();   // the app really goes now, so the hub's reconnects fail
        CHECK(waitFor([&] { return hub.apps().empty(); }, 5000), "hub no longer lists it");
        hub.stop();
    }

    // the app exits and removes its manifest: the hub drops it
    {
        FakeApp app;
        app.start();
        app.writeManifest(dir, myPid());
        Hub hub(fastHub(dir));
        hub.start();
        CHECK(waitFor([&] { return hub.apps().size() == 1; }, 5000), "connected");
        app.shutdown();
        fs::remove(fs::path(dir) / "kaal.json");
        CHECK(waitFor([&] { return hub.apps().empty() && !hub.link("kaal"); }, 5000), "manifest gone: hub drops the app");
        hub.stop();
    }

    // a manifest whose pid is not running is ignored
    {
        FakeApp app;
        app.start();
        app.writeManifest(dir, 2000000000L, "ghost");
        Hub hub(fastHub(dir));
        hub.rescanNow();
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        CHECK(!hub.link("ghost") && hub.apps().empty() && app.hellos.load() == 0, "dead-pid manifest ignored");
        CHECK(scanManifests(dir).empty(), "scan skips the dead pid");
        hub.stop();
        app.shutdown();
    }

    std::error_code ec;
    fs::remove_all(tmp, ec);
    return testSummary("kalink");
}
