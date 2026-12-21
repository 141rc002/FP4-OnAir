// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The GRIB2 reader (dect2/sonde/grib2.h) and the NOAA GFS winds (dect2/sonde/sonde_wx_noaa.h): the data templates 5.0, 5.2 and 5.3 (orders
// 1 and 2) on generated messages, the refusal of template 5.40, a saved NOMADS answer (UGRD, VGRD, HGT at 850 / 500 / 250 hPa), HTML
// instead of GRIB, and the NOMADS URL including a point at the date line. No network.
#include "dect2/sonde/grib2.h"
#include "dect2/sonde/sonde_wx_noaa.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include "../common/test_util.h"
#include "grib2_enc.h"
using namespace dect2;

namespace {
std::string dataDir() {
#ifdef DECT2_SOURCE_DIR
    return std::string(DECT2_SOURCE_DIR) + "/tests/data/sonde/predict/";
#else
    return "tests/data/sonde/predict/";
#endif
}
std::vector<uint8_t> readBytes(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
const grib2::Field* find(const std::vector<grib2::Field>& f, int cat, int num, double levelPa) {
    for (const auto& x : f) if (x.category == cat && x.number == num && std::fabs(x.levelValue - levelPa) < 1) return &x;
    return nullptr;
}

void roundTrip(const char* name, int tmpl, int order, const grib2enc::Opt& o = grib2enc::Opt()) {
    const int nx = 7, ny = 5;
    std::vector<double> v;
    for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) v.push_back(1000 + 3.5 * i - 2.25 * j);
    const std::vector<uint8_t> msg = grib2enc::encode(v, nx, ny, tmpl, order, o);
    std::vector<grib2::Field> f; std::string err;
    const bool ok = grib2::parse(msg, f, err);
    CHECK(ok && f.size() == 1, "%s: parse %d fields %zu err '%s'", name, (int)ok, f.size(), err.c_str());
    if (!ok || f.size() != 1) return;
    const grib2::Field& x = f[0];
    CHECK(x.nx == nx && x.ny == ny && x.v.size() == v.size(), "%s: grid %d x %d, %zu values", name, x.nx, x.ny, x.v.size());
    CHECK(x.category == 2 && x.number == 2 && x.levelType == 100 && std::fabs(x.levelValue - 50000) < 1e-6, "%s: product %d/%d level %g", name, x.category, x.number, x.levelValue);
    const double wantDLon = (o.scan & 0x80) ? -1 : 1, wantDLat = (o.scan & 0x40) ? 1 : -1;
    CHECK(std::fabs(x.lat1 - o.lat1) < 1e-9 && std::fabs(x.lon1 - 10) < 1e-9 && std::fabs(x.dLat - wantDLat) < 1e-9 && std::fabs(x.dLon - wantDLon) < 1e-9, "%s: origin %g %g step %g %g", name, x.lat1, x.lon1, x.dLat, x.dLon);
    CHECK(x.fcstHours == 6, "%s: forecast hour %d", name, x.fcstHours);
    CHECK(std::fabs(x.refUnix - 1797811200.0) < 1, "%s: run time %.0f", name, x.refUnix);
    double worst = 0;
    for (size_t i = 0; i < v.size() && i < x.v.size(); i++) worst = std::max(worst, std::fabs((double)x.v[i] - v[i]));
    CHECK(worst < 0.01, "%s: worst error %g", name, worst);
}
}  // namespace

int main() {
    roundTrip("simple 5.0", 0, 0);
    roundTrip("complex 5.2", 2, 0);
    roundTrip("complex 5.3 order 1", 3, 1);
    roundTrip("complex 5.3 order 2", 3, 2);
    {   // the parts the plain messages leave at zero: binary scale, width reference, lengths lenRef + stored * increment, a southern first
        // point (sign bit), the other scanning directions
        grib2enc::Opt o; o.E = -1;
        roundTrip("simple 5.0, E = -1", 0, 0, o);
        roundTrip("complex 5.2, E = -1", 2, 0, o);
        o = grib2enc::Opt(); o.widthRef = true; o.varLen = true;
        roundTrip("complex 5.2, width reference, lengths with increment", 2, 0, o);
        roundTrip("complex 5.3 order 1, width reference, lengths with increment", 3, 1, o);
        roundTrip("complex 5.3 order 2, width reference, lengths with increment", 3, 2, o);
        o = grib2enc::Opt(); o.E = -2; o.widthRef = true; o.varLen = true; o.lat1 = -12.5; o.scan = 0xC0;
        roundTrip("complex 5.3 order 2, everything, south, -i +j", 3, 2, o);
        o = grib2enc::Opt(); o.lat1 = -0.5; o.scan = 0x00;
        roundTrip("simple 5.0, south, +i -j", 0, 0, o);
    }
    {   // a second message with a length near 2^64 must not wrap the bounds check
        std::vector<double> v(35, 1000.0); v[5] = 1003;
        std::vector<uint8_t> msg = grib2enc::encode(v, 7, 5, 0);
        std::vector<uint8_t> two = msg;
        two.insert(two.end(), {'G', 'R', 'I', 'B', 0, 0, 0, 2, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xf0});
        two.insert(two.end(), 64, 0);
        std::vector<grib2::Field> f; std::string err;
        CHECK(!grib2::parse(two, f, err) && f.empty() && !err.empty(), "a huge second length was accepted");
    }

    {   // a template that is not supported is named
        std::vector<double> v(35, 1000.0);
        const std::vector<uint8_t> msg = grib2enc::encode(v, 7, 5, 40);
        std::vector<grib2::Field> f; std::string err;
        CHECK(!grib2::parse(msg, f, err), "template 5.40 was accepted");
        CHECK(err.find("5.40") != std::string::npos, "5.40 error does not name the template: '%s'", err.c_str());
    }
    {   // a cut-short message is refused, not read past its end
        std::vector<double> v(35, 1000.0); v[3] = 1001;
        std::vector<uint8_t> msg = grib2enc::encode(v, 7, 5, 3, 2);
        msg.resize(msg.size() - 9);
        std::vector<grib2::Field> f; std::string err;
        CHECK(!grib2::parse(msg, f, err) && f.empty(), "a cut message was accepted");
    }
    {   // HTML (the run is not posted yet) is not GRIB
        const std::string h = "<html><body>Data file is not present</body></html>";
        std::vector<grib2::Field> f; std::string err;
        CHECK(!grib2::parse(std::vector<uint8_t>(h.begin(), h.end()), f, err), "HTML was accepted");
        CHECK(err.find("not a GRIB2") != std::string::npos, "HTML error: '%s'", err.c_str());
        sondepred::ForecastWinds w;
        CHECK(!sondepred::gribToForecast(f, {{54.5, 25.5}}, w, err) && err.find("not a GRIB2") != std::string::npos, "empty field list error: '%s'", err.c_str());
    }

    {   // the real NOMADS answer (saved)
        const std::vector<uint8_t> b = readBytes(dataDir() + "nomads_gfs_sample.grib2");
        CHECK(b.size() > 1000 && b.size() < 50000, "sample size %zu", b.size());
        std::vector<grib2::Field> f; std::string err;
        const bool ok = grib2::parse(b, f, err);
        CHECK(ok && f.size() == 9, "sample: parse %d, %zu fields, '%s'", (int)ok, f.size(), err.c_str());
        const grib2::Field* z = find(f, 3, 5, 85000);
        CHECK(z && !z->v.empty(), "sample: no HGT at 850 hPa");
        if (z) {
            CHECK(z->nx == 5 && z->ny == 5 && z->dLat > 0 && z->dLon > 0, "sample grid %d x %d step %g %g", z->nx, z->ny, z->dLat, z->dLon);
            for (float h : z->v) CHECK(h > 1000 && h < 1700, "HGT 850 hPa %g m", (double)h);
        }
        for (const auto& x : f)
            if (x.category == 2) for (float w : x.v) CHECK(std::fabs(w) < 120, "wind component %g", (double)w);
        sondepred::ForecastWinds w;
        const bool g = sondepred::gribToForecast(f, {{54.5, 25.5}}, w, err);
        CHECK(g && w.cols.size() == 1 && w.cols[0].levels.size() == 1 && w.cols[0].levels[0].size() == 3, "sample forecast: %d, %zu cols, '%s'", (int)g, w.cols.size(), err.c_str());
        if (g && !w.cols.empty() && !w.cols[0].levels.empty()) {
            const auto& L = w.cols[0].levels[0];
            CHECK(L.size() == 3 && L[0].zM < L[1].zM && L[1].zM < L[2].zM, "heights not increasing");
            CHECK(w.source == "NOAA GFS", "source '%s'", w.source.c_str());
            CHECK(std::fabs(w.cols[0].lat - 54.5) <= 0.126 && std::fabs(w.cols[0].lon - 25.5) <= 0.126, "column at %g %g", w.cols[0].lat, w.cols[0].lon);
            double ve, vn;
            CHECK(w.at(54.5, 25.5, 5000, w.cols[0].times[0], ve, vn) && std::hypot(ve, vn) < 120, "interpolated wind");
        }
        // without the heights nothing can be placed
        std::vector<grib2::Field> noZ;
        for (const auto& x : f) if (!(x.category == 3 && x.number == 5)) noZ.push_back(x);
        CHECK(!sondepred::gribToForecast(noZ, {{54.5, 25.5}}, w, err) && !err.empty(), "forecast without HGT was accepted");
    }

    {   // the URL
        const double now = 1766300000, T = now + 7200;
        const std::string u = sondepred::nomadsUrl({{54.68, 25.28}}, T, now, 0);
        const std::string want =
            "https://nomads.ncep.noaa.gov/cgi-bin/filter_gfs_0p25.pl?dir=/gfs.20251221/00/atmos&file=gfs.t00z.pgrb2.0p25.f009&var_UGRD=on&var_VGRD=on&var_HGT=on"
            "&lev_1000_mb=on&lev_975_mb=on&lev_950_mb=on&lev_925_mb=on&lev_900_mb=on&lev_850_mb=on&lev_800_mb=on&lev_750_mb=on&lev_700_mb=on&lev_650_mb=on"
            "&lev_600_mb=on&lev_550_mb=on&lev_500_mb=on&lev_450_mb=on&lev_400_mb=on&lev_350_mb=on&lev_300_mb=on&lev_250_mb=on&lev_200_mb=on&lev_150_mb=on"
            "&lev_100_mb=on&lev_70_mb=on&lev_50_mb=on&lev_40_mb=on&lev_30_mb=on&lev_20_mb=on&lev_15_mb=on&lev_10_mb=on"
            "&subregion=&leftlon=24.78&rightlon=25.78&toplat=55.18&bottomlat=54.18";
        CHECK(u == want, "url:\n%s\nwant:\n%s", u.c_str(), want.c_str());
        const std::string back = sondepred::nomadsUrl({{54.68, 25.28}}, T, now, 6);   // the run 6 h earlier
        CHECK(back.find("gfs.20251220/18/atmos&file=gfs.t18z.pgrb2.0p25.f015") != std::string::npos, "run back 6 h: %.150s", back.c_str());
        const std::string base = sondepred::nomadsUrl({{54.68, 25.28}}, T, now, 0, "http://127.0.0.1:9");
        CHECK(base.compare(0, 18, "http://127.0.0.1:9") == 0, "base not used");
        // antimeridian: the box stays on one side, left < right, at most 10 degrees
        for (double lon : {179.9, -179.9, 0.1, -0.1}) {
            const std::string a = sondepred::nomadsUrl({{10.0, lon}, {10.5, lon + 0.3}}, T, now, 0);
            double l = -1, r = -1;
            const size_t pl = a.find("leftlon="), pr = a.find("rightlon=");
            if (pl != std::string::npos && pr != std::string::npos) { l = std::atof(a.c_str() + pl + 8); r = std::atof(a.c_str() + pr + 9); }
            CHECK(l >= 0 && r <= 360 && l < r && r - l <= 10.0001, "lon %g: box %g .. %g", lon, l, r);
        }
        const std::string wide = sondepred::nomadsUrl({{10.0, 20.0}, {10.0, 40.0}}, T, now, 0);
        const double l = std::atof(wide.c_str() + wide.find("leftlon=") + 8), r = std::atof(wide.c_str() + wide.find("rightlon=") + 9);
        CHECK(r - l <= 10.0001 && l <= 20.0 && r >= 20.0, "wide set: box %g .. %g", l, r);
    }
    return testSummary("sonde_grib2");
}
