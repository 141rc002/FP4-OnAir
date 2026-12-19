// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// DAB+ test transmitter: a slide show picture in the PAD (ETSI TS 102 563 clause 5.2, EN 300 401 clause 7.4, EN 301 234). Written from the standards,
// without the receiver's code (dab_pad.cpp).
#include "dect2/dab/dab_gen.h"
#include <algorithm>
#include <cstring>
#include "dect2/common/crc.h"
#include "dect2/common/endian.h"

namespace dect2 {
namespace dabgen {

namespace {
constexpr int kW = 80, kH = 60;
constexpr uint16_t kTransportId = 0x1234;
constexpr int kSub = 16;              // bytes of a data subfield (content indicator length index 4)

uint32_t crc32(const uint8_t* d, size_t n, uint32_t crc = 0) { return dect2::crc::crc32Update(crc, d, n); }
void put32(std::vector<uint8_t>& v, uint32_t x) { dect2::endian::putBe32(v, x); }
void chunk(std::vector<uint8_t>& png, const char* type, const std::vector<uint8_t>& data) {
    put32(png, (uint32_t)data.size());
    std::vector<uint8_t> td(type, type + 4);
    td.insert(td.end(), data.begin(), data.end());
    png.insert(png.end(), td.begin(), td.end());
    put32(png, crc32(td.data(), td.size()));
}

// Palette entry i: bar i / 32 of eight colours, darkening with i % 32. 254 = black, 255 = white.
void palette(int i, uint8_t rgb[3]) {
    static const uint8_t base[8][3] = {{255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0}, {255, 0, 255}, {255, 0, 0}, {0, 0, 255}, {40, 40, 40}};
    if (i == 254) { rgb[0] = rgb[1] = rgb[2] = 0; return; }
    if (i == 255) { rgb[0] = rgb[1] = rgb[2] = 255; return; }
    const int k = 255 - (i % 32) * 6;
    for (int c = 0; c < 3; c++) rgb[c] = (uint8_t)(base[i / 32][c] * k / 255);
}
int pixel(int x, int y) {
    if (x == 0 || y == 0 || x == kW - 1 || y == kH - 1) return 255;
    if (x * kH / kW == y || (kW - 1 - x) * kH / kW == y) return 254;             // the two diagonals
    return (x * 8 / kW) * 32 + y * 31 / (kH - 1);
}

std::vector<uint8_t> be16crc(const uint8_t* d, size_t n) { const uint16_t c = crc16(d, (int)n); return {(uint8_t)(c >> 8), (uint8_t)c}; }

// One MSC data group of the MOT (EN 301 234 header mode): CRC, segment field, user access field with the transport id, one segment
std::vector<uint8_t> dataGroup(int type, const std::vector<uint8_t>& seg, uint16_t tid = kTransportId) {
    std::vector<uint8_t> g = {(uint8_t)(0x40 | 0x20 | 0x10 | type), 0x00, 0x80, 0x00, 0x12, (uint8_t)(tid >> 8), (uint8_t)tid};
    g.push_back((uint8_t)(seg.size() >> 8)); g.push_back((uint8_t)seg.size());      // segmentation header: repetition count 0, segment size
    g.insert(g.end(), seg.begin(), seg.end());
    const std::vector<uint8_t> c = be16crc(g.data(), g.size());
    g.insert(g.end(), c.begin(), c.end());
    return g;
}
} // namespace

void slideImage(int& w, int& h, std::vector<uint8_t>& rgba) {
    w = kW; h = kH;
    rgba.assign((size_t)kW * kH * 4, 255);
    for (int y = 0; y < kH; y++) for (int x = 0; x < kW; x++) { uint8_t c[3]; palette(pixel(x, y), c); std::memcpy(&rgba[((size_t)y * kW + x) * 4], c, 3); }
}

std::vector<uint8_t> slidePng() {
    std::vector<uint8_t> png = {137, 80, 78, 71, 13, 10, 26, 10};
    std::vector<uint8_t> ihdr;
    put32(ihdr, kW); put32(ihdr, kH);
    for (uint8_t b : {8, 3, 0, 0, 0}) ihdr.push_back(b);
    chunk(png, "IHDR", ihdr);
    std::vector<uint8_t> plte;
    for (int i = 0; i < 256; i++) { uint8_t c[3]; palette(i, c); plte.insert(plte.end(), c, c + 3); }
    chunk(png, "PLTE", plte);
    std::vector<uint8_t> raw;                                   // filter type 0 and the palette indices of every row
    for (int y = 0; y < kH; y++) { raw.push_back(0); for (int x = 0; x < kW; x++) raw.push_back((uint8_t)pixel(x, y)); }
    std::vector<uint8_t> z = {0x78, 0x01, 0x01, (uint8_t)(raw.size() & 0xFF), (uint8_t)(raw.size() >> 8), (uint8_t)(~raw.size() & 0xFF), (uint8_t)((~raw.size() >> 8) & 0xFF)};
    z.insert(z.end(), raw.begin(), raw.end());                  // one stored deflate block
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
    put32(z, b << 16 | a);
    chunk(png, "IDAT", z);
    chunk(png, "IEND", {});
    return png;
}

namespace {
struct PadItem { int type; std::vector<uint8_t> d; };   // an X-PAD data subfield: its application type (1 length indicator, 2 label, 12 / 13 data group) and bytes

// The data stream element of one access unit that carries a single X-PAD with this subfield (the X-PAD sits backwards in front of the F-PAD)
std::vector<uint8_t> padOf(const PadItem& it) {
    // content indicator: length index 0 = 4 bytes, 3 = 12, 4 = 16, 5 = 24 bytes
    const size_t n = it.d.size();
    const int idx = n == 4 ? 0 : n == 12 ? 3 : n == 16 ? 4 : 5;
    std::vector<uint8_t> xp = {(uint8_t)((idx << 5) | it.type), 0x00};
    xp.insert(xp.end(), it.d.begin(), it.d.end());
    std::vector<uint8_t> d(xp.rbegin(), xp.rend());
    d.push_back(0x20);                                                                       // F-PAD: type 0, variable size X-PAD
    d.push_back(0x02);                                                                       // content indicator flag
    std::vector<uint8_t> out = {0x80, (uint8_t)d.size()};                                    // data stream element, instance 0, count
    out.insert(out.end(), d.begin(), d.end());
    return out;
}

// The MOT object (header: core + ContentName; body = the picture) as subfields: for each data group the length indicator, then 16 byte pieces
std::vector<PadItem> motItems(const std::vector<uint8_t>& body, const char* name, int subtype, uint16_t tid) {
    std::vector<uint8_t> head(7, 0);
    const size_t nl = std::strlen(name);
    const size_t hsize = 7 + 2 + 1 + nl;                        // core, parameter id + length, character set, text
    head[0] = (uint8_t)(body.size() >> 20); head[1] = (uint8_t)(body.size() >> 12); head[2] = (uint8_t)(body.size() >> 4);
    head[3] = (uint8_t)((body.size() << 4) | (hsize >> 9)); head[4] = (uint8_t)(hsize >> 1);
    head[5] = (uint8_t)(((hsize & 1) << 7) | (2 << 1) | 0);     // content type 2 = image
    head[6] = (uint8_t)subtype;                                 // 1 JFIF, 3 PNG
    head.push_back((3 << 6) | 0x0C); head.push_back((uint8_t)(nl + 1)); head.push_back(0);
    head.insert(head.end(), name, name + nl);
    std::vector<PadItem> items;
    for (const auto& g : {dataGroup(3, head, tid), dataGroup(4, body, tid)}) {
        std::vector<uint8_t> l = {(uint8_t)((g.size() >> 8) & 0x3F), (uint8_t)g.size()};
        const std::vector<uint8_t> c = be16crc(l.data(), 2);
        l.insert(l.end(), c.begin(), c.end());
        items.push_back({1, l});
        for (size_t p = 0; p < g.size(); p += kSub) {
            PadItem it{p == 0 ? 12 : 13, std::vector<uint8_t>(kSub, 0)};
            std::memcpy(it.d.data(), &g[p], std::min((size_t)kSub, g.size() - p));
            items.push_back(it);
        }
    }
    return items;
}

// One dynamic label segment (or command) as a subfield: the prefix, the bytes, the CRC-16, padded to 12 or 24 bytes
PadItem labelItem(std::vector<uint8_t> s) {
    const std::vector<uint8_t> c = be16crc(s.data(), s.size());
    s.insert(s.end(), c.begin(), c.end());
    s.resize(s.size() <= 12 ? 12 : 24, 0);
    return {2, s};
}
} // namespace

std::vector<std::vector<uint8_t>> slideDse(size_t nAu) {
    const std::vector<PadItem> items = motItems(slidePng(), "OnAir SDR test slide", 3, kTransportId);
    std::vector<std::vector<uint8_t>> out(nAu);
    for (size_t j = 0; j < nAu && j < items.size(); j++) out[j] = padOf(items[j]);
    // the rest of the loop: the dynamic label, two segments (16 and 8 characters) sent over and over, each in one X-PAD with a type 2 indicator
    const char* label = "OnAir SDR Melody - test tune";
    const size_t ll = std::strlen(label);
    for (size_t j = items.size(); j < nAu; j++) {
        const size_t seg = (j - items.size()) % 2, from = seg * 16, n = std::min<size_t>(16, ll - from);
        std::vector<uint8_t> sg = {(uint8_t)((seg == 0 ? 0x40 : 0x20) | (n - 1)), (uint8_t)(seg == 0 ? 0x00 : seg << 4)};   // first / last, length - 1; charset 0 (EBU Latin) or the number
        sg.insert(sg.end(), label + from, label + from + n);
        out[j] = padOf(labelItem(sg));
    }
    return out;
}

namespace {
size_t cpCount(const std::string& s, size_t from, size_t to) {   // UTF-8 characters in s[from, to)
    size_t n = 0;
    for (size_t i = from; i < to && i < s.size(); i++) if (((unsigned char)s[i] & 0xC0) != 0x80) n++;
    return n;
}
}

std::vector<std::vector<uint8_t>> stationDse(const TxLive& st, int toggle) {
    std::vector<PadItem> dls;
    const std::string line = st.line();
    if (!line.empty()) {
        bool ascii = true;
        for (unsigned char c : line) if (c >= 0x80) ascii = false;
        const int charset = ascii ? 0 : 15;
        std::vector<std::string> segs;   // up to 16 bytes each, never inside a character
        for (size_t i = 0; i < line.size();) {
            size_t n = std::min<size_t>(16, line.size() - i);
            while (n > 1 && i + n < line.size() && ((unsigned char)line[i + n] & 0xC0) == 0x80) n--;
            segs.push_back(line.substr(i, n));
            i += n;
        }
        for (size_t k = 0; k < segs.size(); k++) {
            std::vector<uint8_t> sg = {(uint8_t)((toggle << 7) | (k == 0 ? 0x40 : 0) | (k + 1 == segs.size() ? 0x20 : 0) | (segs[k].size() - 1)),
                                       (uint8_t)(k == 0 ? charset << 4 : k << 4)};
            sg.insert(sg.end(), segs[k].begin(), segs[k].end());
            dls.push_back(labelItem(sg));
        }
        // DL Plus (TS 102 980): the title and the artist of the song in the label, by character
        if (!st.title.empty()) {
            struct T { int type; size_t start, len; };
            std::vector<T> tags;
            const size_t total = cpCount(line, 0, line.size());
            size_t tStart = 0;
            if (!st.artist.empty()) {
                const size_t aLen = cpCount(st.artist, 0, st.artist.size());
                tags.push_back({4, 0, aLen});
                tStart = aLen + 3;
            }
            tags.push_back({1, tStart, cpCount(st.title, 0, st.title.size())});
            std::vector<uint8_t> d;
            std::vector<T> ok;
            for (const T& t : tags) if (t.start < total && t.len > 0 && t.start < 128) ok.push_back({t.type, t.start, std::min<size_t>({t.len, total - t.start, 128 - t.start})});
            if (!ok.empty()) {
                ok.resize(std::min<size_t>(ok.size(), 2));
                d.push_back((uint8_t)((toggle << 3) | 0x04 | (ok.size() - 1)));   // item toggle, item running, number of tags - 1
                for (const T& t : ok) { d.push_back((uint8_t)t.type); d.push_back((uint8_t)t.start); d.push_back((uint8_t)(t.len - 1)); }
                std::vector<uint8_t> sg = {(uint8_t)((toggle << 7) | 0x40 | 0x20 | 0x10 | 0x02), (uint8_t)(d.size() - 1)};   // a command segment: DL Plus
                sg.insert(sg.end(), d.begin(), d.end());
                dls.push_back(labelItem(sg));
            }
        }
    }
    std::vector<PadItem> pic;
    if (!st.picture.empty()) {
        const std::string kind = txPictureKind(st.picture.data(), st.picture.size());
        if (!kind.empty() && st.picture.size() <= 50 * 1024)
            pic = motItems(st.picture, kind == "png" ? "slide.png" : "slide.jpg", kind == "png" ? 3 : 1, (uint16_t)(0x4000 + (st.version & 0x3FFF)));   // a new transport id per change
    }
    if (dls.empty() && pic.empty()) return {};
    // the loop: every 6th access unit one label item, the others the picture's pieces; a multiple of 12 (6 and 4 access units to a superframe)
    size_t L = 12;
    while (L / 6 < dls.size() || L - L / 6 < pic.size()) L += 12;
    std::vector<std::vector<uint8_t>> out(L);
    size_t di = 0, pi = 0;
    for (size_t j = 0; j < L; j++) {
        if (j % 6 == 0) { if (!dls.empty()) out[j] = padOf(dls[di++ % dls.size()]); }
        else if (pi < pic.size()) out[j] = padOf(pic[pi++]);
    }
    return out;
}

} // namespace dabgen
} // namespace dect2
